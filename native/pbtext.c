// Resource bounded, no network, no system application calls or input capture.
// On-device libmini-nmt.so is loaded here, outside the miniapp host.
#define _GNU_SOURCE
#include "textwork.h"
#include "cache.h"
#include "penkey.h"
#include "samples.h"
#include "../perflab/measure.h"
#include <signal.h>
#include <stddef.h>
#include <sys/prctl.h>
#include <sys/wait.h>
static TextState job;
static PenWatch watch;
static int fd=-1;
static double started;
static const char *self;
static void save(void){
    job.elapsed=(int)(wall()-started+.5);
    if(pwrite(fd,&job,offsetof(TextState,stop),0)!=(ssize_t)offsetof(TextState,stop))_exit(5);
}
static int check(void){
    if(pen_hit(&watch,0))return JOB_SCAN;
    int stop=0;
    if(pread(fd,&stop,sizeof stop,offsetof(TextState,stop))!=sizeof stop || stop || access(self,R_OK))return JOB_CANCEL;
    int t=temp(),b=batt();
    if(t<0||t>55000||b<0||b>=4100||charge()<12)return JOB_LIMIT;
    if(mem()<68000)return JOB_MEMORY;
    if(job.kind==TXT_TRANSLATE && (actual()!=job.rate||!job.rate))return JOB_CLOCK;
    return 0;
}
static int problem;
static int allow(void){
    static unsigned n;
    if(pen_hit(&watch,0))problem=JOB_SCAN;
    else if((n++%8)==0)problem=check();
    return !problem;
}
static int warm(void){
    nice(12);
    for(int i=0;i<2;i++){
        int n=warm_files(i,allow);
        if(n<0)return problem?problem:JOB_FAILED;
        job.n=i+1;save();
    }
    return JOB_DONE;
}
static int one_direction(int zh){
    if(mem()<155000)return JOB_MEMORY;
    cpp_init();
    void *handle=lib(YD "libs/libmini-nmt.so");
    int (*init)(const Str*,const Str*,int)=sym(handle,"_Z4InitRKNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEEES6_i");
    void (*infer)(Str*,const Str*)=sym(handle,"_Z15TranslatorParasRKNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEEE");
    void (*destroy)(void)=sym(handle,"_Z7Destroyv");
    const unsigned reference[]={0x1c1bed40,0xf96841e0,0xafa5ec9e,0x09f18a5c,0xe1473abc,0x5efc2a6a};
    int status=0;
    {
        if((status=check())!=0)return status;
        Str dir=borrow(zh?"c2e":"e2c"),root=borrow(YD "nmt/");
        double t=wall();
        if(init(&dir,&root,2)!=0)return JOB_FAILED;
        job.loaded[zh]=(int)(wall()-t+.5);save();
        for(int k=zh?4:0;k<(zh?6:4);k++){
            if((status=check())!=0)break;
            Str in=borrow(samples[k]),out={0};
            t=wall();
            infer(&out,&in);
            job.delay[k]=(int)(wall()-t+.5);
            if(!out.data||!out.size||out.size>8192||hash32(out.data,out.size)!=reference[k])status=JOB_OUTPUT;
            drop(&out);
            if(status || (status=check())!=0)break;
            job.n=k+1;save();
        }
        destroy();
        if(status)return status;
    }
    return JOB_DONE;
}
// The stock engine retains some state after Destroy(). Running c2e after
// e2c in the SAME address space changes the last translation and its cost.
// One short, isolated child per direction, never both models simultaneously.
static int translate(void){
    pid_t owner=getpid();
    for(int zh=0;zh<2;zh++){
        int status=check();if(status)return status;
        pid_t child=fork();
        if(child<0)return JOB_FAILED;
        if(!child){
            if(prctl(PR_SET_PDEATHSIG,SIGTERM) || getppid()!=owner)_exit(JOB_CANCEL);
            pen_close(&watch);
            signal(SIGTERM,SIG_DFL);
            alarm(16);
            _exit(one_direction(zh));
        }
        int rc=-1;pid_t done;
        // Never let an in-flight 60-word test monopolize a real scan.
        for(;;){
            done=waitpid(child,&rc,WNOHANG);
            if(done==child || (done<0 && errno!=EINTR))break;
            int stop=0,scan=pen_hit(&watch,28);
            if(scan || pread(fd,&stop,4,offsetof(TextState,stop))!=4 || stop){
                kill(child,SIGTERM);
                do{done=waitpid(child,&rc,0);}while(done<0 && errno==EINTR);
                return scan?JOB_SCAN:JOB_CANCEL;
            }
        }
        if(done!=child || !WIFEXITED(rc))return JOB_FAILED;
        TextState progress;
        if(pread(fd,&progress,sizeof progress,0)!=sizeof progress ||
           progress.magic!=TEXT_MAGIC || progress.token!=job.token)return JOB_FAILED;
        job=progress;
        if(WEXITSTATUS(rc)!=JOB_DONE)return WEXITSTATUS(rc)>=JOB_FAILED && WEXITSTATUS(rc)<=JOB_SCAN
            ?WEXITSTATUS(rc):JOB_FAILED;
        if(job.n!=(zh?6:4))return JOB_FAILED;
    }
    return JOB_DONE;
}
int main(int argc,char **argv) {
    if(argc!=2 || !same_device())return 1;
    char *end=NULL;
    unsigned long token=strtoul(argv[1],&end,10);
    if(!token || *end || token>UINT32_MAX)return 1;
    self=argv[0];
    int null=open("/dev/null",O_RDWR);if(null<0)return 1;
    for(int i=0;i<3;i++)dup2(null,i);
    long lim=sysconf(_SC_OPEN_MAX);for(int i=3;i<lim;i++)close(i);
    sigset_t mask;sigemptyset(&mask);sigprocmask(SIG_SETMASK,&mask,NULL);
    signal(SIGTERM,SIG_DFL);signal(SIGALRM,SIG_DFL);signal(SIGCHLD,SIG_DFL);alarm(22);
    struct rlimit core={0};setrlimit(RLIMIT_CORE,&core);
    prctl(PR_SET_NAME,"pb-text",0,0,0);
    fd=text_file(O_RDWR);
    if(fd<0 || flock(fd,LOCK_EX|LOCK_NB))return 2;
    started=wall();
    if(pread(fd,&job,sizeof job,0)!=sizeof job || job.magic!=TEXT_MAGIC ||
       job.token!=token || job.state!=JOB_WORK ||
       (job.kind!=TXT_WARM && job.kind!=TXT_TRANSLATE))return 3;
    if(job.stop){job.state=JOB_CANCEL;save();return 0;}
    if(mem()<110000){job.state=JOB_MEMORY;save();return 4;}
    int ctl=open("/dev/mem",O_RDONLY|O_SYNC|O_CLOEXEC);
    if(ctl<0){job.state=JOB_FAILED;save();return 4;}
    clk=mmap(NULL,4096,PROT_READ,MAP_SHARED,ctl,0x03002000);
    close(ctl);
    if(clk==MAP_FAILED || !actual()){job.state=JOB_CLOCK;save();return 4;}
    job.rate=actual();save();
    int initial=pen_start(&watch)?JOB_SCAN:check();
    int result=initial?initial:(job.kind==TXT_WARM?warm():translate());
    pen_close(&watch);
    job.state=result;save();
    return result==JOB_DONE?0:5;
}
