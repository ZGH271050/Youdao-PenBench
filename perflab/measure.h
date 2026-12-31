#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <dlfcn.h>
#include "clock_hw.h"
#define YD "/oem/YoudaoDictPen/output/"
static double msec(clockid_t clock) {
    struct timespec ts;
    if(clock_gettime(clock,&ts)) abort();
    return (double)ts.tv_sec * 1000.0 + ts.tv_nsec * 0.000001;
}
static double wall(void){return msec(CLOCK_MONOTONIC);}
static double cpu(void){return msec(CLOCK_PROCESS_CPUTIME_ID);}
static int value(const char *p){
    int val=-1;FILE *f=fopen(p,"r"); if(!f)return -1;
    if(fscanf(f,"%d",&val)!=1)val=-1;
    fclose(f);return val;
}
static int label(const char *p,const char *key){
    FILE *f=fopen(p,"r");char line[160];int n=-1;
    if(!f) return -1;
    while(fgets(line,sizeof line,f)){
        if(!strncmp(line,key,strlen(key)) && sscanf(line+strlen(key),"%d",&n)==1)break;
    }
    fclose(f); return n;
}
static int rss(void){return label("/proc/self/status","VmRSS:");}
static int mem(void){return label("/proc/meminfo","MemAvailable:");}
static int temp(void){return value("/sys/class/thermal/thermal_zone0/temp");}
static int batt(void){return value("/sys/class/thermal/thermal_zone1/temp");}
static int charge(void){return value("/sys/class/power_supply/battery/capacity");}
static unsigned tpu(void){
    FILE *f=fopen("/proc/interrupts","r");
    if(!f)return ~0u;
    unsigned n=~0u;char s[160];
    while(fgets(s,sizeof s,f)){
        if(strstr(s,"cvi-tpu-tdma") && sscanf(s,"%*d: %u",&n)==1) break;
    }
    fclose(f);return n;
}
static void check_env(int kb,unsigned duration){
    struct rlimit lim={0};setrlimit(RLIMIT_CORE,&lim);
    alarm(duration);
    setvbuf(stdout,NULL,_IOLBF,0);
    if(!same_device() || mem()<kb || temp()<0 || temp()>55000 || batt()<0 || batt()>4200 || charge()<20){
        fprintf(stderr,"Incompatible or insufficient headroom\n");exit(2);
    }
    int fd=open("/dev/mem",O_RDONLY|O_SYNC|O_CLOEXEC);
    if(fd<0)exit(2);
    clk=mmap(NULL,4096,PROT_READ,MAP_SHARED,fd,0x03002000);close(fd);
    if(clk==MAP_FAILED || !actual())exit(2);
    printf("LAB init mhz=%d temp=%d batt=%d cap=%d available=%d tpu_irq=%u tpll=%08x sel=%08x tdiv=%08x en=%08x\n",actual(),temp(),batt(),charge(),mem(),tpu(),rd(0x90c),rd(0x20),rd(0x54),rd(0x00));
}
static void *lib(const char *path) {
    void *handle=dlopen(path,RTLD_NOW|RTLD_LOCAL);
    if(!handle){fprintf(stderr,"%s\n",dlerror());exit(3);}
    return handle;
}
static void *sym(void *handle,const char *name){
    void *p=dlsym(handle,name);
    if(!p){fprintf(stderr,"%s\n",dlerror());exit(3);}return p;
}
/* ARM32 libstdc++ (C++11 string ABI). Only read-only borrowed inputs.
   Destroy returned strings with libstdc++'s matching destructor. */
typedef struct{const char *data; uint32_t size; union{char local[16];unsigned cap;} storage;} Str;
_Static_assert(sizeof(Str)==24,"ARM32 string ABI");
static Str borrow(const char *s){size_t n=strlen(s);return(Str){s,n,{.cap=n}};}
static void (*drop)(Str*);
static void cpp_init(void) {
    drop=sym(lib("libstdc++.so.6"),"_ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEED1Ev");
}
static unsigned hash32(const void *data,size_t n){
    const unsigned char *p=data;unsigned r=2166136261u;
    while(n--)r=(r^(*p++))*16777619u;
    return r;
}
