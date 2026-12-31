#pragma once
#include <fcntl.h>
#include <poll.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/input.h>
#include <stdint.h>
enum { SCAN_KEY=212 };
// This pen reports an ARM32 timeval even when built with time64.
typedef struct {uint32_t sec,us;uint16_t type,key;int32_t value;} PenEvent;
_Static_assert(sizeof(PenEvent)==16,"input event size");
static inline int scan_fd(void){
    int fd=open("/dev/input/event1",O_NONBLOCK|O_RDONLY|O_CLOEXEC);
    unsigned char bits[128]={0};char name[56]={0};
    if(fd<0)return -1;
    if(ioctl(fd,EVIOCGNAME(sizeof name),name)<0 || strcmp(name,"gpio-keys") ||
       ioctl(fd,EVIOCGBIT(EV_KEY,sizeof bits),bits)<0 ||
       !(bits[SCAN_KEY/8] & (1u<<(SCAN_KEY%8)))){close(fd);return -1;}
    return fd;
}
static inline int key_down(int fd){
    unsigned char keys[128]={0};
    if(ioctl(fd,EVIOCGKEY(sizeof keys),keys)<0)return -1;
    return (keys[SCAN_KEY/8]>>(SCAN_KEY%8))&1;
}
// The field stores fd+1. An all-zero object owns no kernel resources.
// No grab, no writes, and no registration outside a running test.
typedef struct{int ref;} PenWatch;
static inline int pen_event(const PenEvent *e,int n){
    for(int i=0;i<n;i++)
        if((e[i].type==EV_KEY && e[i].key==SCAN_KEY && e[i].value==1) ||
           (e[i].type==EV_SYN && e[i].key==SYN_DROPPED))return 1;
    return 0;
}
static inline void pen_close(PenWatch *p){
    if(p->ref)close(p->ref-1);
    p->ref=0;
}
static inline int pen_hit(PenWatch *p,int ms){
    if(!p->ref){if(ms>0)usleep(ms*1000);return 0;}
    struct pollfd f={.fd=p->ref-1,.events=POLLIN};
    int rc=poll(&f,1,ms);
    if(rc==0||(rc<0&&errno==EINTR))return 0;
    if(rc<0||!(f.revents&POLLIN))return 1;
    PenEvent ev[16];
    int n=read(f.fd,ev,sizeof ev);
    if(n<0 && (errno==EAGAIN || errno==EINTR))return 0;
    return n<=0 || n%sizeof(PenEvent) || pen_event(ev,n/(int)sizeof(PenEvent));
}
static inline int pen_start(PenWatch *p){
    pen_close(p);int fd=scan_fd();if(fd<0)return 1;
    p->ref=fd+1;
    if(key_down(fd)!=0 || pen_hit(p,0)){pen_close(p);return 1;}
    return 0;
}
