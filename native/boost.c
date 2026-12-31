#define _GNU_SOURCE
#include "clock_hw.h"
#include "bench.h"
#include <dlfcn.h>
#include <sys/wait.h>
#include <stdio.h>
#include <limits.h>
#include <signal.h>
#ifndef SESSION_TEST
static int voltage_read(void){
    FILE *f=fopen(DCDC2_ROOT "microvolts","r");
    if(!f)return 0;
    int uv=0;
    int ok=fscanf(f,"%d",&uv)==1 && uv>0 && uv%1000==0 && valid_mv(uv/1000);
    fclose(f);
    return ok?uv/1000:0;
}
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
int boost_preference(int *mv){
    *mv=DEFAULT_MV;
    int fd=preference_fd(O_RDONLY);
    if(fd<0)return DEFAULT_MHZ;
    uint32_t v[4]={0};
    ssize_t len=pread(fd,v,sizeof v,0);
    close(fd);
    if(!full_rate((int)v[0]))return DEFAULT_MHZ;
    // Import only a still-supported 1.6.x rate. A damaged/short 1.7 record
    // must never be interpreted as an old high-frequency preference.
    if(len==8 && v[0]<=1400 && v[1]==(v[0]^0x50424631u))return (int)v[0];
    if(len!=12 || !confirm_pair((int)v[0],(int)v[1]) ||
       v[2]!=((v[0]<<16)^v[1]^0x50424637u))return DEFAULT_MHZ;
    *mv=(int)v[1];return (int)v[0];
}
int boost_save(int mhz,int mv){
    if(!confirm_pair(mhz,mv))return 0;
    int fd=preference_fd(O_RDWR|O_CREAT);
    if(fd<0)return 0;
    uint32_t v[3]={(uint32_t)mhz,(uint32_t)mv,((uint32_t)mhz<<16)^(uint32_t)mv^0x50424637u},back[3]={0};
    int ok=pwrite(fd,v,sizeof v,0)==sizeof v && !ftruncate(fd,sizeof v) &&
        pread(fd,back,sizeof back,0)==sizeof back && !memcmp(v,back,sizeof v);
    close(fd);
    return ok;
}
static uint64_t pending,debounce;
static int desired,desired_mhz,desired_mv,local_error;
void boost_refresh(Boost *b){
    int locked=0,words[5]={0},prior=0,prior_mv=0;
    int fd=state_fd(O_RDONLY);
    if(fd>=0){
        locked=flock(fd,LOCK_SH|LOCK_NB)<0 && errno==EWOULDBLOCK;
        if(pread(fd,words,sizeof words,0)!=sizeof words)memset(words,0,sizeof words);
        if(!locked)prior=read_claim(fd,&prior_mv);
        close(fd);
    }
    int n=clock_read(),mv=n?voltage_read():0;
    int reason=(unsigned)words[0]<=B_LAST?words[0]:B_FAIL;
    int mode=locked && (words[2]==M_MANUAL || words[2]==M_SCAN)?words[2]:M_OFF;
    int transition=locked && (words[1] || mode==M_OFF);
    if(pending){
        int correct=!transition && mode==desired && mv==desired_mv && !prior &&
            (desired==M_SCAN || n==(desired==M_MANUAL?desired_mhz:STOCK_MHZ));
        if(correct || now_ns()>=pending){
            if(!correct && !reason)local_error=B_FAIL;
            pending=0;
        }
    }
    if(!n && !pending && !transition)reason=B_UNSUPPORTED;
    int orphan=!locked && !pending && (prior || full_rate(n));
    if(orphan)reason=B_RECOVER;
    else if(n && !pending && !locked && mv!=DEFAULT_MV && !reason)reason=B_POWER;
    int t=temperature();
    *b=(Boost){.mhz=n,.mv=mv,.orphan=orphan,.reason=reason?reason:local_error,.busy=pending!=0 || transition,.guarded=locked,
        .degrees=t<0?-1:(t+5)/10,.mode=mode,.scans=words[3],.last_ms=words[4],.target=pending?desired:mode};
}
// next is explicit. A stale tap on an ON switch must never start a new
// session after the worker has stopped. No automatic retries.
int boost_request(Boost *b,int next,int mhz,int mv,int confirmed){
    if(next!=M_OFF && next!=M_MANUAL && next!=M_SCAN)return 0;
    if(next==M_MANUAL && !allowed_full(mhz,mv,confirmed))return 0;
    if(next!=M_MANUAL && (mv!=DEFAULT_MV || confirmed || mhz!=(next==M_SCAN?DEFAULT_MHZ:STOCK_MHZ)))return 0;
    int shown=b->mhz,shown_mv=b->mv,mode=b->mode;
    if(b->busy || (next!=M_OFF && now_ns()<debounce))return 0;
    boost_refresh(b);
    if(b->busy || b->mode!=mode || (mode!=M_SCAN && shown!=b->mhz))return 0;
    if(next!=M_OFF && (b->orphan || !shown || !valid_mv(b->mv) || shown_mv!=b->mv ||
         (mode!=M_MANUAL && b->mv!=DEFAULT_MV) || (mode==M_OFF && shown!=STOCK_MHZ)))return 0;
    local_error=0;
    int ok=0;
    if(b->guarded){
        int fd=state_fd(O_RDWR);
        int cmd=next==M_OFF?CMD_STOP:next==M_SCAN?CMD_DYNAMIC:full_command(mhz,mv,confirmed);
        if(fd>=0){
            int prev[3]={0};
            if(cmd && flock(fd,LOCK_SH|LOCK_NB)<0 && errno==EWOULDBLOCK &&
               pread(fd,prev,sizeof prev,0)==sizeof prev && !prev[1] && prev[2]==mode)
                ok=pwrite(fd,&cmd,4,4)==4;
            close(fd);
        }
    }else if(next!=M_OFF || b->orphan){
        char name[ACTION_SIZE];
        const char *action=next==M_SCAN?"scan":next==M_OFF?"restore":full_launch(name,mhz,mv);
        ok=action && asset_launch("pbclock",action);
    }
    if(!ok)local_error=B_FAIL;
    else{
        desired=next;
        desired_mhz=mhz;
        desired_mv=mv;
        uint64_t now=now_ns();
        pending=now+2200000000ull;debounce=now+550000000ull;
    }
    boost_refresh(b);
    return ok;
}
