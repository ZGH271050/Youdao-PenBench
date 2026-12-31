#define _GNU_SOURCE
#include "clock_hw.h"
#include "bench.h"
#include <dlfcn.h>
#include <sys/wait.h>
#include <stdio.h>
#include <limits.h>
#include <signal.h>
#ifndef SESSION_TEST
static int clock_read(void){
    if(!same_device()) return 0;
    int fd=open("/dev/mem",O_RDONLY|O_CLOEXEC|O_SYNC);
    if(fd<0) return 0;
    clk=mmap(NULL,4096,PROT_READ,MAP_SHARED,fd,0x03002000);
    close(fd);
    if(clk==MAP_FAILED) return 0;
    int n=actual();
    if(n==1000 && !eligible()) n=0;
    munmap((void*)clk,4096);clk=NULL;
    return n;
}
int asset_launch(const char *name,const char *action){
    Dl_info info;
    if(!dladdr((void*)asset_launch,&info) || !info.dli_fname) return 0;
    const char *p=strstr(info.dli_fname,"/libs/");
    if(!p || p-info.dli_fname>=PATH_MAX-32) return 0;
    char path[PATH_MAX];
    if(strlen(name)>16) return 0;
    snprintf(path,sizeof path,"%.*s/assets/%s",(int)(p-info.dli_fname),info.dli_fname,name);
    if(access(path,R_OK)) return 0;
    char *args[]={"/lib/ld-linux-armhf.so.3",path,(char*)action,NULL};
    char *env[]={"LANG=C","PATH=/bin:/usr/bin",NULL};
    pid_t child=fork();
    if(child<0) return 0;
    if(!child){
        if(setsid()<0) _exit(1);
        pid_t detached=fork();
        if(detached<0) _exit(1);
        if(detached) _exit(0);
        execve(args[0],args,env);
        _exit(127);
    }
    int status=-1;
    while(waitpid(child,&status,0)<0 && errno==EINTR){}
    return status==0 || (status==-1 && errno==ECHILD);
}
#endif
// This value is a preference only. The guard never reads it and no
// confirmation is saved. tmpfs resets both the choice and control on boot.
#ifndef RATE_PREF
#define RATE_PREF STATE "-rate"
#endif
static int preference_fd(int flags){
    int fd=open(RATE_PREF,flags|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK,0600);
    if(fd<0)return -1;
    struct stat st;
    if(fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_uid!=geteuid() ||
       st.st_nlink!=1 || (st.st_mode&0077) ||
       flock(fd,((flags&O_CREAT)?LOCK_EX:LOCK_SH)|LOCK_NB)){
        close(fd);return -1;
    }
    return fd;
}
int boost_preference(void){
    int fd=preference_fd(O_RDONLY);
    if(fd<0)return DEFAULT_MHZ;
    uint32_t v[3]={0};
    int valid=pread(fd,v,sizeof v,0)==8 && v[1]==(v[0]^0x50424631u) && full_rate((int)v[0]);
    close(fd);
    return valid?(int)v[0]:DEFAULT_MHZ;
}
int boost_save(int mhz){
    if(!full_rate(mhz))return 0;
    int fd=preference_fd(O_RDWR|O_CREAT);
    if(fd<0)return 0;
    uint32_t v[2]={(uint32_t)mhz,(uint32_t)mhz^0x50424631u},back[2]={0};
    int ok=pwrite(fd,v,sizeof v,0)==sizeof v && !ftruncate(fd,sizeof v) &&
        pread(fd,back,sizeof back,0)==sizeof back && !memcmp(v,back,sizeof v);
    close(fd);
    return ok;
}
static uint64_t pending,debounce;
static int desired,desired_mhz,local_error;
void boost_refresh(Boost *b){
    int locked=0,words[5]={0};
    int fd=state_fd(O_RDONLY);
    if(fd>=0){
        locked=flock(fd,LOCK_SH|LOCK_NB)<0 && errno==EWOULDBLOCK;
        if(pread(fd,words,sizeof words,0)!=sizeof words)memset(words,0,sizeof words);
        close(fd);
    }
    int n=clock_read();
    int reason=(unsigned)words[0]<=B_LAST?words[0]:B_FAIL;
    int mode=locked && (words[2]==M_MANUAL || words[2]==M_SCAN)?words[2]:M_OFF;
    int transition=locked && (words[1] || mode==M_OFF);
    if(pending){
        int correct=!transition && mode==desired &&
            (desired==M_SCAN || n==(desired==M_MANUAL?desired_mhz:STOCK_MHZ));
        if(correct || now_ns()>=pending){
            if(!correct && !reason)local_error=B_FAIL;
            pending=0;
        }
    }
    if(!n && !pending && !transition)reason=B_UNSUPPORTED;
    if(full_rate(n) && !locked && !pending)reason=B_RECOVER;
    int t=temperature();
    *b=(Boost){.mhz=n,.reason=reason?reason:local_error,.busy=pending!=0 || transition,.guarded=locked,
        .degrees=t<0?-1:(t+5)/10,.mode=mode,.scans=words[3],.last_ms=words[4],.target=pending?desired:mode};
}
// next is explicit. A stale tap on an ON switch must never start a new
// session after the worker has stopped. No automatic retries.
int boost_request(Boost *b,int next,int mhz,int confirmed){
    if(next!=M_OFF && next!=M_MANUAL && next!=M_SCAN)return 0;
    if(next==M_MANUAL && !allowed_full(mhz,confirmed))return 0;
    if(next==M_SCAN && mhz!=DEFAULT_MHZ)return 0;
    int shown=b->mhz,mode=b->mode;
    if(b->busy || (next!=M_OFF && now_ns()<debounce))return 0;
    boost_refresh(b);
    if(b->busy || b->mode!=mode || (mode!=M_SCAN && shown!=b->mhz))return 0;
    if(next!=M_OFF && (!shown || (mode==M_OFF && shown!=STOCK_MHZ)))return 0;
    local_error=0;
    int ok=0;
    if(b->guarded){
        int fd=state_fd(O_RDWR);
        int cmd=next==M_OFF?CMD_STOP:next==M_SCAN?CMD_DYNAMIC:full_command(mhz,confirmed);
        if(fd>=0){
            int prev[3]={0};
            if(cmd && flock(fd,LOCK_SH|LOCK_NB)<0 && errno==EWOULDBLOCK &&
               pread(fd,prev,sizeof prev,0)==sizeof prev && !prev[1] && prev[2]==mode)
                ok=pwrite(fd,&cmd,4,4)==4;
            close(fd);
        }
    }else if(next!=M_OFF || full_rate(shown)){
        const char *action=next==M_SCAN?"scan":next==M_OFF?"restore":full_rate(mhz)->action;
        ok=asset_launch("pbclock",action);
    }
    if(!ok)local_error=B_FAIL;
    else{
        desired=next;
        desired_mhz=mhz;
        uint64_t now=now_ns();
        pending=now+2200000000ull;debounce=now+550000000ull;
    }
    boost_refresh(b);
    return ok;
}
