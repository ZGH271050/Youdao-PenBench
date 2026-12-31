// Clock layout verified against this S6 Pro's 4.19.164 FIT. No generic MMIO API.
#pragma once
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/file.h>
#include "boost.h"
#ifndef STATE
#define STATE "/tmp/penbench-8001797697600226-clock"
#endif
#include "device_serial.h"
#define STOCK 0x05508101u
#define TARGET 0x07608101u
enum { SELECT=0x20, BYPASS=0x30, DIV0=0x40, DIV1=0x44, STATUS=0x904, MPLL=0x908, FPLL=0x910 };
static int same_device(void){
    const char *paths[]={"/proc/cmdline","/proc/version","/proc/device-tree/clock-controller/compatible"};
    const char *expect[]={"serialno=" PEN_SERIAL " ","4.19.164-tag--g4584812ba2ce-dirty","cvitek,cv182x-clk"};
    for(int i=0;i<3;i++){
        char buf[512]={0};
        int fd=open(paths[i],O_RDONLY|O_CLOEXEC);
        if(fd<0) return 0;
        int n=read(fd,buf,sizeof buf-1);close(fd);
        if(n<=0 || !strstr(buf,expect[i])) return 0;
        if(i==1 && !strstr(buf,"Tue Jan 20 20:10:25 CST 2026")) return 0;
    }
    return 1;
}
static inline int state_fd(int flags){
    int fd=open(STATE,flags|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK,0600);
    struct stat st;
    if(fd<0) return -1;
    if(fstat(fd,&st) || st.st_uid!=geteuid() || (st.st_mode&0077) ||
       !S_ISREG(st.st_mode) || st.st_nlink!=1){close(fd);return -1;}
    return fd;
}
static volatile uint32_t *clk;
static inline uint32_t rd(unsigned off){
    uint32_t v=clk[off/4];
#ifndef MOCK_CLOCK
    __asm__ volatile("dsb sy":::"memory");
#endif
    return v;
}
static int cpu_path(void){
    return (rd(SELECT)&0x4001)==0x4001 && !(rd(BYPASS)&1) && rd(DIV0)==0x10009 &&
           (rd(STATUS)&0x10001)==0x10000;
}
static int actual(void){
    if(!cpu_path()) return 0;
    uint32_t csr=rd(MPLL);
    return csr==STOCK?STOCK_MHZ:full_mhz(csr);
}
static int standby(void){
    return (rd(SELECT)&0x4000) && rd(FPLL)==0x07788101 && rd(DIV1)==1 &&
           (rd(STATUS)&0x40004)==0x40000;
}
static inline int eligible(void){
    return actual()==1000 && rd(SELECT)==0xfffffeff && rd(BYPASS)==0 && standby() &&
        (rd(STATUS)&0x70007)==0x70000;
}
