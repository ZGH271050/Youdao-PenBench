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
#define STOCK 0x05508101u
#define TARGET 0x07608101u
#define DCDC2_ROOT "/sys/class/regulator/regulator.2/"
// The original state header and diagnostics occupy bytes 0..43. A valid
// nonzero claim indicates that this helper may have a voltage request to undo.
enum { CLAIM_OFFSET=44 };
static inline int read_claim(int fd,int *mv){
    uint32_t words[2]={0};
    ssize_t got=pread(fd,words,sizeof words,CLAIM_OFFSET);
    *mv=0;
    if(got==0 || (got==sizeof words && !words[0] && !words[1]))return 0;
    if(got!=sizeof words || words[1]!=(words[0]^0x56434c37u))return -1;
    int mhz=command_mhz((int)words[0],mv);
    return mhz && *mv>DEFAULT_MV?mhz:-1;
}
enum { SELECT=0x20, BYPASS=0x30, DIV0=0x40, DIV1=0x44, STATUS=0x904, MPLL=0x908, FPLL=0x910 };
#include "identity.h"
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
