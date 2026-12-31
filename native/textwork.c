#include "textwork.h"
#include "bench.h"
#include "boost.h"
#include <stddef.h>
#include <stdio.h>
void text_refresh(TextJob *j){
    TextState v={0};
    int fd=text_file(O_RDONLY),locked=0;
    if(fd>=0){
        locked=flock(fd,LOCK_SH|LOCK_NB)<0 && errno==EWOULDBLOCK;
        if(pread(fd,&v,sizeof v,0)!=sizeof v||v.magic!=TEXT_MAGIC||v.state<JOB_WORK||v.state>JOB_SCAN||
           (v.kind!=TXT_WARM&&v.kind!=TXT_TRANSLATE)||v.n<0||v.n>6)v=(TextState){0};
        close(fd);
    }
    if(j->waiting){
        if(v.token==j->data.token && v.kind==j->waiting &&
           (locked || v.state!=JOB_WORK))j->waiting=0;
        else if(now_ns()<j->deadline)return;
        else{j->waiting=0;j->data.state=JOB_FAILED;text_stop(j);return;}
    }
    if(v.token){
        j->data=v;
        if(!locked && v.state==JOB_WORK)j->data.state=JOB_FAILED;
    }
}
void text_begin(TextJob *j,int kind){
    text_refresh(j);
    if(j->waiting || j->data.state==JOB_WORK)return;
    // Reserve an ID and publish the cancel flag before the detached worker
    // starts. A fast Back tap cannot race the worker's initialization.
    int fd=text_file(O_CREAT|O_RDWR);
    if(fd<0 || flock(fd,LOCK_EX|LOCK_NB)){
        if(fd>=0)close(fd);
        j->data.state=JOB_FAILED;
        return;
    }
    uint32_t token=(uint32_t)(now_ns()/1000u)|1;
    if(token==j->data.token)token^=2;
    j->data=(TextState){.magic=TEXT_MAGIC,.token=token,.kind=kind,.state=JOB_WORK};
    char action[32];
    snprintf(action,sizeof action,"%u",token);
    if(pwrite(fd,&j->data,sizeof j->data,0)!=sizeof j->data){
        close(fd);j->data.state=JOB_FAILED;return;
    }
    close(fd);
    if(!asset_launch("pbtext",action)){text_stop(j);j->data.state=JOB_FAILED;return;}
    j->waiting=kind;j->deadline=now_ns()+2500000000ULL;
}
void text_stop(TextJob *j){
    if(!j->data.token)return;
    int fd=text_file(O_RDWR);
    if(fd>=0){
        TextState current;
        if(pread(fd,&current,sizeof current,0)==sizeof current &&
            current.magic==TEXT_MAGIC && current.token==j->data.token && current.state==JOB_WORK){
            int x=1;
            ssize_t r=pwrite(fd,&x,sizeof x,offsetof(TextState,stop));(void)r;
        }
        close(fd);
    }
}
