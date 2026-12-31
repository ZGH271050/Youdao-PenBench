#include "bench.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
enum { BYTES=4*1024*1024, LINES=BYTES/64, PIXELS=560*170, LOOPS=4096 };
static volatile uint32_t checksum;
uint64_t now_ns(void){
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;
}
int temperature(void){
    FILE *f=fopen("/sys/class/thermal/thermal_zone0/temp","r");
    if(!f) return -1;
    int t;
    int ok=fscanf(f,"%d",&t);
    fclose(f);
    return ok==1 && t>=0 && t<200000 ? (t+50)/100:-1;
}
void finish(Kernel *k){
    free(k->a); free(k->b);
    *k=(Kernel){0};
}
static uint32_t random32(uint32_t *seed){
    uint32_t v=*seed;
    v^=v<<13;v^=v>>17;v^=v<<5;
    return *seed=v;
}
int prepare(Kernel *k,int id){
    finish(k);
    k->id=id;
    if(id<COPY) return 1;
    unsigned bytes=id<=CHASE?BYTES:PIXELS*4;
    if(posix_memalign((void**)&k->a,64,bytes) ||
       (id!=CHASE && posix_memalign((void**)&k->b,64,bytes))){
        finish(k);return 0;
    }
    uint32_t seed=0x15ab93fe;
    if(id==CHASE){
        // Insert each new line behind an existing node, forming one cycle.
        k->a[0]=0;
        for(unsigned i=1;i<LINES;i++){
            unsigned j=((random32(&seed)>>16)*i>>16)*16;
            k->a[i*16]=k->a[j]; k->a[j]=i*16;
        }
    }else{
        for(unsigned i=0;i<bytes/4;i++) k->a[i]=random32(&seed);
        memset(k->b,0x97,bytes);
    }
    return 1;
}
static void integer(void){
    unsigned a=0,b=1,c=2,d=3,n=LOOPS;
    __asm__ volatile(
        "1:\n.rept 32\n"
        "add %0,%0,#1\nadd %1,%1,#3\nadd %2,%2,#5\nadd %3,%3,#7\n"
        ".endr\nsubs %4,%4,#1\nbne 1b"
        :"+&r"(a),"+&r"(b),"+&r"(c),"+&r"(d),"+&r"(n)::"cc");
    checksum=a+b+c+d;
}
static void floating(void){
    unsigned n=LOOPS,out;
    // Eight independent 128-bit accumulators. Each instruction is
    // 4 lanes x (multiply + add), with no reduction on the critical path.
    __asm__ volatile(
        "vmov.f32 q0,#1.0\nvmov.f32 q1,#0.5\n"
        "veor q8,q8,q8\nveor q9,q9,q9\nveor q10,q10,q10\nveor q11,q11,q11\n"
        "veor q12,q12,q12\nveor q13,q13,q13\nveor q14,q14,q14\nveor q15,q15,q15\n"
        "1:\n.rept 8\n"
        "vfma.f32 q8,q0,q1\nvfma.f32 q9,q0,q1\nvfma.f32 q10,q0,q1\nvfma.f32 q11,q0,q1\n"
        "vfma.f32 q12,q0,q1\nvfma.f32 q13,q0,q1\nvfma.f32 q14,q0,q1\nvfma.f32 q15,q0,q1\n"
        ".endr\nsubs %1,%1,#1\nbne 1b\nvmov.32 %0,d16[0]"
        :"=r"(out),"+r"(n)::"cc","q0","q1","q8","q9","q10","q11","q12","q13","q14","q15");
    checksum=out;
}
static inline uint32_t lerp(uint32_t a,uint32_t b,unsigned w){
    unsigned v=256-w;
    return ((((a&0xff00ff)*v+(b&0xff00ff)*w)>>8)&0xff00ff) |
           ((((a&0xff00)*v+(b&0xff00)*w)>>8)&0xff00) | 0xff000000;
}
static void blend(const uint32_t *restrict src,uint32_t *restrict dst){
    for(int i=0;i<PIXELS;i++) dst[i]=lerp(dst[i],src[i],(src[i]>>24)+1);
}
static void scale(const uint32_t *restrict src,uint32_t *restrict dst){
    // Fixed point 320x180 to 560x170, including both endpoints.
    for(int y=0;y<170;y++){
        int v=y*(179*256)/169;
        const uint32_t *a=src+(v>>8)*320,*b=a+(y==169?0:320);
        for(int x=0;x<560;x++){
            int u=x*(319*256)/559,i=u>>8,j=i+(x!=559);
            *dst++=lerp(lerp(a[i],a[j],u&255),lerp(b[i],b[j],u&255),v&255);
        }
    }
}
enum { STEPS=4096 };
static void batch(Kernel *k){
    switch(k->id){
    case INT32_ADD: integer();break;
    case SIMD_FP: floating();break;
    case COPY: memcpy(k->b,k->a,BYTES);break;
    case CHASE:
        for(int i=0;i<STEPS;i++) k->cursor=k->a[k->cursor];
        break;
    case BLEND: blend(k->a,k->b);break;
    case SCALE: scale(k->a,k->b);break;
    }
    // No copy, pixel store, or dependent load may be discarded or hoisted.
    __asm__ volatile(""::"r"(k):"memory");
}
double measure(Kernel *k,int ms){
    static const double work[]={LOOPS*128.0/1e9,LOOPS*64.0*8/1e9,BYTES/1e6,STEPS,PIXELS/1e6,PIXELS/1e6};
    uint64_t start=now_ns(),elapsed;
    unsigned count=0;
    do{
        batch(k); count++;
        elapsed=now_ns()-start;
    }while(elapsed<(uint64_t)ms*1000000);
    double total=work[k->id]*count;
    return k->id==CHASE?elapsed/total:total*1e9/elapsed;
}
void summarize(Result *r,int id){
    double x[N];
    for(int i=0;i<N;i++){
        int j=i;
        while(j && x[j-1]>r->sample[i]){x[j]=x[j-1];j--;}
        x[j]=r->sample[i];
    }
    r->median=x[N/2]; r->best=x[id==CHASE?0:N-1];
}
