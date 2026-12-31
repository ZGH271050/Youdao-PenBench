#pragma once
#include <poll.h>
#include <sys/ioctl.h>
#include <linux/input.h>
#include "scan.h"
static uint64_t boot_ms(void){
    struct timespec t;clock_gettime(CLOCK_BOOTTIME,&t);
    return (uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;
}
#include "penkey.h"
static int lamps_idle(void){
    return number("/sys/class/gpio/gpio491/value")==0 &&
           number("/sys/class/gpio/gpio492/value")==0;
}
static int still_idle(int fd){
    struct pollfd p={.fd=fd,.events=POLLIN};
    int stop=1;
    return lamps_idle() && pread(state,&stop,4,4)==4 && !stop &&
        key_down(fd)==0 && poll(&p,1,0)==0;
}
static int busy_since_last(void){
    static uint64_t before,idle;
    FILE *f=fopen("/proc/stat","r"); if(!f)return 0;
    unsigned long long a,b,c,d,e,g,h;
    int n=fscanf(f,"cpu %llu %llu %llu %llu %llu %llu %llu",&a,&b,&c,&d,&e,&g,&h); fclose(f);
    if(n!=7)return 0;
    uint64_t sum=a+b+c+d+e+g+h;
    int busy=before && sum>before && 100*(d+e-idle)<40*(sum-before);
    before=sum;idle=d+e;
    return busy;
}
static int progress_state(int mode,int count,int duration){
    int v[3]={mode,count,duration};
    return pwrite(state,v,sizeof v,8)==sizeof v;
}
static int scan_monitor(pid_t guardian,const char *asset){
    prctl(PR_SET_NAME,"pb-scan",0,0,0);
    int fd=scan_fd();
    if(fd<0)return B_NO_KEY;
    if(key_down(fd)<0 || number("/sys/class/gpio/gpio491/value")<0 ||
        number("/sys/class/gpio/gpio492/value")<0){close(fd);return B_SENSOR;}
    struct pollfd p={.fd=fd,.events=POLLIN};
    Scan s={0};
    int count=0,ms=0,code=0;
    if(!progress_state(M_SCAN,0,0))code=B_FAIL;
    uint64_t last=0;
    while(!code&&!cancel&&getppid()==guardian){
        int stop=0;
        if(pread(state,&stop,4,4)!=4){code=B_FAIL;break;}
        if(stop)break;
        if(access(asset,R_OK)){code=B_REMOVED;break;}
        if(!s.active&&!eligible()){code=B_COOLING;break;}
        if(s.active){
            if(actual()!=DEFAULT_MHZ || !standby()){code=B_COOLING;break;}
            code=health();
            if(code)break;
            uint64_t now=boot_ms();
            if(now-last>=120){
                int busy=busy_since_last();last=now;
                if(scan_due(&s,now,busy) && (now-s.start>=BURST_LIMIT ||
                    (s.released && now-s.released>=SCAN_TAIL_LIMIT) || still_idle(fd))){
                    code=restore();if(code)break;
                    *in_switch=0;
                    ms=boot_ms()-s.start;scan_end(&s,boot_ms());
                    if(!progress_state(M_SCAN,count,ms)){code=B_FAIL;break;}
                }
            }
        }
        int wait=s.active?145:s.released?32:560;
        int rc=poll(&p,1,wait);
        if(rc<0 && errno==EINTR)continue;
        if(rc<0 || p.revents&(POLLERR|POLLHUP|POLLNVAL)){code=B_NO_KEY;break;}
        if(p.revents&POLLIN){
            PenEvent ev[16];
            int n=read(fd,ev,sizeof ev);
            if(n<0&&(errno==EAGAIN||errno==EINTR))continue;
            if(n<=0||n%sizeof *ev){code=B_NO_KEY;break;}
            for(int i=0;i<n/(int)sizeof *ev;i++){
                if(ev[i].type==EV_SYN && ev[i].key==SYN_DROPPED){code=B_NO_KEY;break;}
                if(ev[i].type==EV_KEY && ev[i].key==SCAN_KEY)
                    scan_key(&s,boot_ms(),ev[i].value);
            }
            if(code)break;
            continue; // drain any additional queued press before changing the PLL
        }
        uint64_t now=boot_ms();
        if(!s.active && s.released && now-s.released>=SCAN_GRACE &&
           scan_ready(&s,now,lamps_idle() && key_down(fd)==0)){
            if(pread(state,&stop,4,4)!=4||stop||cancel||getppid()!=guardian){
                code=stop?B_OK:B_INTERRUPTED;break;
            }
            if(goal->mhz!=DEFAULT_MHZ){code=B_UNSUPPORTED;break;}
            if(!battery_readable()){code=B_BATTERY;break;}
            *in_switch=1;
            code=timed_enable(still_idle,fd);
            if(code==SKIP_BEFORE_WRITE){
                *in_switch=0;code=0;scan_end(&s,boot_ms());continue;
            }
            if(code)break;
            publish_detail();
            last=boot_ms();busy_since_last();count++;
            if(!progress_state(M_SCAN,count,ms)){code=B_FAIL;break;}
        }
        if(stop)break;
    }
    close(fd);
    return cancel||getppid()!=guardian?B_INTERRUPTED:code;
}
