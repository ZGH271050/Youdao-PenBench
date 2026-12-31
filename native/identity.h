#pragma once
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>

// Device-tree strings include a terminal NUL. Reject extra compatibles,
// truncated reads and near matches before any clock registers are accessed.
static int identity_matches(const char *path,const char *expected,size_t length){
    unsigned char data[256];
    if(length>=sizeof data) return 0;
    int fd=open(path,O_RDONLY|O_CLOEXEC);
    if(fd<0) return 0;
    size_t used=0;
    while(used<=length){
        ssize_t n=read(fd,data+used,length+1-used);
        if(n<0 && errno==EINTR) continue;
        if(n<0){close(fd);return 0;}
        if(!n) break;
        used+=(size_t)n;
    }
    close(fd);
    return used==length && !memcmp(data,expected,length);
}

#define PB_BOARD "Cvitek Cv1826 for Youdao PineApple V0 version"
#define PB_SOC "cvitek,cv182x"
#define PB_CLOCK "cvitek,cv182x-clk"
#define PB_KERNEL "Linux version 4.19.164-tag--g4584812ba2ce-dirty (hardware@jenkins-2) " \
    "(gcc version 6.3.1 20170404 (Linaro GCC 6.3-2017.05)) #1 SMP PREEMPT Tue Jan 20 20:10:25 CST 2026\n"

static int same_device(void){
    return identity_matches("/proc/device-tree/model",PB_BOARD,sizeof PB_BOARD) &&
           identity_matches("/proc/device-tree/compatible",PB_SOC,sizeof PB_SOC) &&
           identity_matches("/proc/device-tree/clock-controller/compatible",PB_CLOCK,sizeof PB_CLOCK) &&
           identity_matches("/proc/version",PB_KERNEL,sizeof PB_KERNEL-1);
}
