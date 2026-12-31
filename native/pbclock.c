// One-boot CPU mode for the validated S6 Pro only. Never reapplies a lost clock.
#define _GNU_SOURCE
#include "clock_hw.h"
#include <stdio.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/resource.h>
#include <sys/prctl.h>
#include <time.h>
static volatile sig_atomic_t cancel;
// Set by the guardian, before forking each new worker. Both sides restore
// only the PLL value owned by that worker. Dynamic mode always uses 1200.
static const FullRate *goal=&full_rates[DEFAULT_SLOT];
static int goal_mv=DEFAULT_MV,expected_mv=DEFAULT_MV;
static void interrupt(int sig){cancel=sig;}
static int number(const char *path){
    FILE *f=fopen(path,"r"); if(!f) return -1;
    int v;int ok=fscanf(f,"%d",&v);fclose(f);return ok==1?v:-1;
}
// Accept every valid percentage, including 0. Keep failed telemetry distinct
// from a low charge, without touching temperature or PMIC protection.
static int capacity_valid(int percent){
    return percent>=0 && percent<=100;
}
static int battery_readable(void){
    return capacity_valid(number("/sys/class/power_supply/battery/capacity"));
}
static int protect(int soc,int bat,int cooling,int enabled,int supply){
    if(soc<0 || bat<0 || cooling<0) return B_SENSOR;
    // SoC is in millidegrees. Battery uses centidegrees and a separate limit.
    if(soc>=OC_SOC_C*1000 || bat>=OC_BAT_C*100) return B_HOT;
    if(cooling || !enabled) return B_COOLING;
    if(!valid_mv(expected_mv) || supply!=expected_mv*1000) return B_POWER;
    return B_OK;
}
#if !defined(MOCK_CLOCK) || defined(SESSION_TEST)
#include "rail.h"
static int rail_clock_safe(void){
    // If thermal throttling changed the divider, leave it untouched. The
    // stock source must be selected and locked before releasing the rail.
    uint32_t div=rd(DIV0);
    return rd(MPLL)==STOCK && rd(SELECT)==0xfffffeff && !rd(BYPASS) &&
        rd(STATUS)==0x70000 && standby() && (div==0x10009 || div==0x20009);
}
#endif
#ifndef MOCK_CLOCK
#include "rail_sysfs.h"
static int health(void){
    char mode[16]={0};
    int fd=open("/sys/class/thermal/thermal_zone0/mode",O_RDONLY);
    if(fd<0) return B_SENSOR;
    int n=read(fd,mode,sizeof mode-1);close(fd);
    if((goal->mhz>DEFAULT_MHZ || goal_mv>DEFAULT_MV) && !battery_readable())return B_BATTERY;
    if(expected_mv>DEFAULT_MV && (goal_mv!=expected_mv || !taken_rail(expected_mv)))return B_POWER;
    return protect(number("/sys/class/thermal/thermal_zone0/temp"),
        number("/sys/class/thermal/thermal_zone1/temp"),
        number("/sys/class/thermal/cooling_device0/cur_state"),
        n>0 && !strcmp(mode,"enabled\n"),number(DCDC2_ROOT "microvolts"));
}
static uint64_t ns(void){
    struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);
    return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;
}
static __attribute__((noinline)) int rate_sample(void){
    unsigned x=0,n=1024;
    uint64_t t=ns();
    __asm__ volatile("1:\n.rept 128\nadd %0,%0,#1\n.endr\nsubs %1,%1,#1\nbne 1b"
        :"+&r"(x),"+&r"(n)::"cc","memory");
    t=ns()-t;
    if(x!=131072 || !t) return -1;
    return 131072000u/t;
}
static void store_clock(unsigned off,uint32_t v){
    clk[off/4]=v;
    __asm__ volatile("dsb sy\nisb":::"memory");
}
#else
static int health(void);
static int rate_sample(void);
static void store_clock(unsigned off,uint32_t v);
static uint64_t ns(void);
#endif
// The fastest sample alone can conceal an unreliable clock. Require three
// in-range measurements. A slower outlier may just be a deschedule. A bad
// sum or a faster-than-allowed sample is always a hard failure.
static int rate_check(int lo,int hi,int *observed){
    int valid=0;
    *observed=0;
    for(int i=0;i<10 && !cancel;i++){
        int rate=rate_sample();
        if(rate>*observed)*observed=rate;
        if(rate<0 || rate>hi)return 0;
        if(rate<lo)valid=0;
        else if(++valid==3)return 1;
    }
    return 0;
}
// Appended to the old five control words, only written with a settled clock.
// No user activity, scanned content or persistent log is recorded.
enum { S_READY, S_BASE, S_TO_AUX, S_AUX, S_PLL, S_TO_MAIN, S_FAST, S_PASSED };
static struct {int stage,base,aux,fast,elapsed_us,lock_us;} detail;
static int mux(int normal){
    if(!standby()) return 0;
    uint32_t v=(rd(SELECT)&~1u)|(unsigned)normal;
    store_clock(SELECT,v);
    return rd(SELECT)==v;
}
static int program(uint32_t csr){
    if((rd(SELECT)&0x4001)!=0x4000 || (csr!=STOCK && csr!=goal->csr)) return 0;
    uint64_t t=ns();
    store_clock(MPLL,csr);
    for(;;){
        uint64_t dt=ns()-t;
        if(dt<=50000)continue;
        int locked=(rd(STATUS)&0x10001)==0x10000 && rd(MPLL)==csr;
        dt=ns()-t;
        if(locked || dt>=5000000){
            if(csr==goal->csr)detail.lock_us=(int)(dt/1000);
            return locked && dt<5000000;
        }
    }
}
static int restore(void){
    if(actual()==1000) return B_OK;
    if(!standby() || (rd(BYPASS)&1)) return B_RECOVER;
    // Only unwind the clock we programmed. A changed CPU divider belongs
    // to the thermal driver: leave it intact, even if it now divides by 2.
    if(rd(MPLL)==goal->csr){
        if(!mux(0) || !program(STOCK)) return B_RECOVER;
    }
    if(rd(MPLL)!=STOCK || (rd(STATUS)&0x10001)!=0x10000) return B_RECOVER;
    if(!(rd(SELECT)&1) && !mux(1)) return B_RECOVER;
    if(rd(DIV0)!=0x10009) return B_COOLING;
    return actual()==1000?B_OK:B_RECOVER;
}
enum { SKIP_BEFORE_WRITE=-1 };
static int arm_clock(int (*idle)(int),int fd){
    memset(&detail,0,sizeof detail);
    if(cancel || !goal || full_rate(goal->mhz)!=goal || !confirm_pair(goal->mhz,goal_mv))return B_UNSUPPORTED;
    if(expected_mv!=goal_mv)return B_POWER;
    int code=health();
    if(code) return code;
    if(cancel || !eligible()) return B_UNSUPPORTED;
    detail.stage=S_BASE;
    if(!rate_check(950,1020,&detail.base))return B_RATE;
    // A new contact can arrive while the stock-speed preflight is running.
    // Only a skipped, write-free attempt may keep listening.
    if(idle && !idle(fd))return SKIP_BEFORE_WRITE;
    if(cancel || !eligible())return B_COOLING;
    detail.stage=S_TO_AUX;
    if(!mux(0))return B_PATH;
    detail.stage=S_AUX;
    if(!rate_check(700,770,&detail.aux))return B_RATE;
    if(cancel || !standby() || rd(MPLL)!=STOCK || rd(DIV0)!=0x10009 ||
       rd(BYPASS)!=0 || rd(SELECT)!=0xfffffefe)return B_COOLING;
    detail.stage=S_PLL;
    if(!program(goal->csr))return B_PLL;
    detail.stage=S_TO_MAIN;
    if(cancel || rd(DIV0)!=0x10009 || rd(BYPASS)!=0 || rd(SELECT)!=0xfffffefe ||
       rd(MPLL)!=goal->csr || !mux(1))return B_PATH;
    detail.stage=S_FAST;
    // Keep the tight timing window even though the picker now uses wider steps.
    if(actual()!=goal->mhz || !rate_check(goal->mhz-19,goal->mhz+9,&detail.fast))return B_RATE;
    if(!standby() || actual()!=goal->mhz)return B_COOLING;
    code=health();if(code)return code;
    detail.stage=S_PASSED;
    return B_OK;
}
static int timed_enable(int (*idle)(int),int fd){
    uint64_t t=ns();
    int result=arm_clock(idle,fd);
    detail.elapsed_us=(int)((ns()-t)/1000);
    return result;
}
static int enable(void){
    return timed_enable(NULL,-1);
}
#if !defined(MOCK_CLOCK) || defined(SESSION_TEST)
static int state=-1;
// Three shared words: clock dirty, owned voltage (mV), monitor progress.
static volatile int *in_switch;
_Static_assert(20+sizeof detail==CLAIM_OFFSET,"control layout");
static int claim_write(int active){
    int mv=0,cmd=full_command(goal->mhz,goal_mv,confirm_pair(goal->mhz,goal_mv));
    if(!cmd || goal_mv<=DEFAULT_MV)return 0;
    uint32_t words[2]={0};
    if(active){words[0]=(uint32_t)cmd;words[1]=words[0]^0x56434c37u;}
    if(pwrite(state,words,sizeof words,CLAIM_OFFSET)!=sizeof words)return 0;
    int seen=read_claim(state,&mv);
    return active?(seen==goal->mhz && mv==goal_mv):seen==0;
}
static int undo(void){
    int rc=*in_switch?restore():B_OK;
    if(in_switch[1]){
        if(!rail_clock_safe() || in_switch[1]!=goal_mv)return B_RECOVER;
        int ok=0;
        for(int i=0;i<3 && !ok;i++){
            if(i)usleep(10000);
            ok=release_rail(goal_mv);
        }
        if(!ok || !claim_write(0))return B_RECOVER;
        in_switch[1]=0;
    }
    expected_mv=DEFAULT_MV;
    if(!rc || (rc==B_COOLING && rail_clock_safe()))*in_switch=0;
    return rc;
}
static void publish_detail(void){
    (void)pwrite(state,&detail,sizeof detail,20);
}
#ifdef SESSION_TEST
static int scan_monitor(pid_t guardian,const char *asset);
static int progress_state(int mode,int count,int duration);
#else
#include "scan_worker.h"
#endif
static int publish(int reason){
    return pwrite(state,&reason,4,0)==4;
}
static int monitor(pid_t guardian,const char *asset){
#ifndef SESSION_TEST
    prctl(PR_SET_NAME,"pb-thermal",0,0,0);
#endif
    if(cancel || getppid()!=guardian)return B_INTERRUPTED;
    int cmd=0;
    if(pread(state,&cmd,4,4)!=4 || cmd || access(asset,R_OK))return B_INTERRUPTED;
    if(!eligible() || !goal || !confirm_pair(goal->mhz,goal_mv))return B_UNSUPPORTED;
    int pre=health();if(pre)return pre;
    *in_switch=1;
    if(goal_mv>DEFAULT_MV){
        if(!free_rail())return B_POWER;
        in_switch[1]=goal_mv;
        if(!claim_write(1) || !acquire_rail(goal_mv))return B_POWER;
        expected_mv=goal_mv;
        usleep(10000);
        if(cancel || getppid()!=guardian || pread(state,&cmd,4,4)!=4 || cmd || access(asset,R_OK))
            return B_INTERRUPTED;
        if(!taken_rail(goal_mv))return B_POWER;
    }
    int code=enable();
    if(!code){
        publish_detail();
        if(!progress_state(M_MANUAL,0,0))code=B_FAIL;
    }
    if(!code && !publish(B_OK)) code=B_FAIL;
    while(!code && !cancel && getppid()==guardian){
        __atomic_fetch_add(&in_switch[2],1,__ATOMIC_RELAXED);
        int stop=0;
        if(pread(state,&stop,4,4)!=4){code=B_FAIL;break;}
        if(stop) break;
        if(access(asset,R_OK)){code=B_REMOVED;break;}
        if(actual()!=goal->mhz || !standby()){code=B_COOLING;break;}
        code=health();
        if(!code)usleep(goal_mv>DEFAULT_MV?100000:250000);
    }
    if(cancel || getppid()!=guardian) code=B_INTERRUPTED;
    return code;
}
static int supervise(const char *asset,int automatic){
    // A second process holds the same lock and restores on worker failure.
    pid_t guardian=getpid(),child=fork();
    if(child<0) return B_FAIL;
    if(child==0){
        if(prctl(PR_SET_PDEATHSIG,SIGTERM) || getppid()!=guardian)_exit(B_INTERRUPTED);
        int code=automatic?scan_monitor(guardian,asset):monitor(guardian,asset);
        int rc=undo();
        if(rc) code=rc;
        publish_detail();
        publish(code);
        _exit(code);
    }
    int status=0;
    // Monitor progress, not the length of an active session. A killed or
    // wedged worker must be reaped before the guardian can undo its changes.
    int watch=!automatic && (goal_mv>DEFAULT_MV || goal->mhz>=1400);
    int last=__atomic_load_n(&in_switch[2],__ATOMIC_RELAXED),stalled=0,timeout=0;
    for(;;){
        if(cancel && !watch)kill(child,SIGTERM);
        pid_t p=waitpid(child,&status,watch?WNOHANG:0);
        if(p==child) break;
        if(p<0 && errno!=EINTR) return B_INTERRUPTED;
        if(watch){
            int pulse=__atomic_load_n(&in_switch[2],__ATOMIC_RELAXED);
            if(pulse!=last){last=pulse;stalled=0;}
            if(cancel || stalled>=16)timeout++;
            if(timeout==1)kill(child,SIGTERM);
            if(timeout==6)kill(child,SIGKILL);
            usleep(100000);
            if(stalled<16)stalled++;
        }
    }
    if(timeout || !WIFEXITED(status)) return B_INTERRUPTED;
    return WEXITSTATUS(status);
}
static int parse_action(const char *action,int *automatic,int *on){
    *automatic=!strcmp(action,"scan");
    *on=strcmp(action,"restore")!=0;
    goal_mv=DEFAULT_MV;
    goal=*automatic || !*on?full_rate(DEFAULT_MHZ):launch_pair(action,&goal_mv);
    return goal!=NULL;
}
static int run_session(const char *asset,int automatic,int on,int msg[5]){
    int reason=B_OK,prior_mv=0,prior=read_claim(state,&prior_mv);
    // After an interrupted previous session only an explicit restore is valid.
    if(prior<0 || (prior && on)){publish(B_RECOVER);return B_RECOVER;}
    if(on){
        if(!goal || !confirm_pair(goal->mhz,goal_mv) || (automatic && (goal->mhz!=DEFAULT_MHZ || goal_mv!=DEFAULT_MV))){
            publish(B_UNSUPPORTED);return B_UNSUPPORTED;
        }
        if(!eligible() || access(asset,R_OK)){publish(B_UNSUPPORTED);return 4;}
        reason=health();
        if(reason){publish(reason);return 4;}
        for(;;){
            reason=supervise(asset,automatic);
            if(reason || cancel || *in_switch || in_switch[1])break;
            int request=0;
            if(pread(state,&request,4,4)!=4){reason=B_FAIL;break;}
            int next=handoff(automatic,request);
            if(next==M_OFF){
                if(request!=CMD_STOP)reason=B_FAIL;
                break;
            }
            int next_mv=DEFAULT_MV;
            const FullRate *new_goal=full_rate(next==M_SCAN?DEFAULT_MHZ:command_mhz(request,&next_mv));
            if(!new_goal){reason=B_FAIL;break;}
            // Retain the exclusive guard lock across a same-tap handoff.
            // The old worker has exited. Require a freshly verified stock
            // state before creating exactly one worker for the new mode.
            if(!eligible()){reason=B_COOLING;break;}
            if(access(asset,R_OK)){reason=B_REMOVED;break;}
            if(read_claim(state,&prior_mv)!=0){reason=B_RECOVER;break;}
            goal=new_goal;goal_mv=next_mv;
            reason=health();if(reason)break;
            automatic=next==M_SCAN;
            memset(&detail,0,sizeof detail);
            if(pwrite(state,msg,5*sizeof(int),0)!=5*sizeof(int)){reason=B_FAIL;break;}
            publish_detail();
        }
    }else{
        // A user can also turn off an orphaned, recognised rate. This
        // path never programs a higher frequency or claims unknown clocks.
        goal=full_rate(prior?prior:actual());
        if(!goal){publish(B_UNSUPPORTED);return 4;}
        if(prior){
            if(rd(MPLL)!=goal->csr && rd(MPLL)!=STOCK){publish(B_RECOVER);return B_RECOVER;}
            goal_mv=prior_mv;in_switch[1]=prior_mv;
        }
        *in_switch=1;
    }
    // The worker may have died at any step, including after restoring
    // the clock but before clearing the shared in-flight flag.
    if(*in_switch || in_switch[1]){
        int rc=undo();
        if(rc)reason=rc;
        else if(on && !reason)reason=B_INTERRUPTED;
    }
    publish(reason);
    return reason;
}
#endif
#ifndef MOCK_CLOCK
int main(int argc,char **argv){
    int automatic,on;
    if(argc!=2 || !parse_action(argv[1],&automatic,&on))return 1;
    if(!same_device() || geteuid()!=0) return 1;
    // Discard descriptors inherited from the miniapp runtime.
    int nullfd=open("/dev/null",O_RDWR);
    if(nullfd<0) return 1;
    for(int i=0;i<3;i++) dup2(nullfd,i);
    long limit=sysconf(_SC_OPEN_MAX);
    for(int i=3;i<limit;i++) close(i);
    prctl(PR_SET_NAME,"pb-restore",0,0,0);
    struct rlimit zero={0,0};setrlimit(RLIMIT_CORE,&zero);
    sigset_t mask;sigemptyset(&mask);sigprocmask(SIG_SETMASK,&mask,NULL);
    struct sigaction sa={.sa_handler=interrupt};
    sigaction(SIGINT,&sa,NULL);sigaction(SIGTERM,&sa,NULL);sigaction(SIGHUP,&sa,NULL);
    signal(SIGCHLD,SIG_DFL);
    state=state_fd(O_CREAT|O_RDWR);
    if(state<0 || flock(state,LOCK_EX|LOCK_NB)) return 2;
    int msg[5]={B_OK,0,M_OFF,0,0};
    if(pwrite(state,msg,5*sizeof(int),0)!=5*sizeof(int)) return 2;
    publish_detail();
    int fd=open("/dev/mem",O_SYNC|O_RDWR|O_CLOEXEC);
    if(fd<0 || flock(fd,LOCK_EX|LOCK_NB)){publish(B_FAIL);return 3;}
    clk=mmap(NULL,4096,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0x03002000);
    if(clk==MAP_FAILED){publish(B_FAIL);return 3;}
    in_switch=mmap(NULL,4096,PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0);
    if(in_switch==MAP_FAILED){publish(B_FAIL);return 3;}
    return run_session(argv[0],automatic,on,msg);
}
#endif
