// Continuous load is intentionally separate from the scored benchmark kernels.
#include "stress.h"
#include "bench.h"
#include "stress_vectors.h"
#include <arm_neon.h>
#include <stdlib.h>
#include <string.h>

// Each repeat includes 6 fused adds and 6 fused subtracts, four lanes each.
_Static_assert(ST_FP_OPS==FP_LOOPS*6*12*4*2,"checked FP32 operations per round");

void stress_release(StressLoad *s){
    free(s->src);
    free(s->dst);
    *s=(StressLoad){0};
}

int stress_prepare(StressLoad *s){
    stress_release(s);
    // The small tail keeps even the final prefetch inside the allocation.
    if(posix_memalign((void**)&s->src,64,ST_BYTES+1024) ||
       posix_memalign((void**)&s->dst,64,ST_BYTES+1024)){
        stress_release(s);
        return 0;
    }
    s->seed=0x8cf09411u;
    s->base=0x80d51c97u;
    s->stride=0x9e3779b9u;
    for(unsigned i=0;i<ST_WORDS;i++)s->src[i]=s->base+i*s->stride;
    return 1;
}

// Six pairs of 4-lane oscillators. The second update uses the just-updated
// first half. Vary both operands and signs across lanes without Inf/NaN.
static int fp_checked(unsigned pattern){
    unsigned k=pattern&1,loops=FP_LOOPS;
    const uint32_t *in=fp_test[k].input;
    uint32_t out[48] __attribute__((aligned(64)));
    __asm__ volatile(
        "vldmia %1,{d0-d15}\nvldmia %2,{d16-d31}\n"
        ".p2align 4\n1:\n.rept 6\n"
        "vfma.f32 q4,q10,q0\nvfma.f32 q5,q11,q1\nvfma.f32 q6,q12,q2\n"
        "vfma.f32 q7,q13,q3\nvfma.f32 q8,q14,q1\nvfma.f32 q9,q15,q2\n"
        "vfms.f32 q10,q4,q2\nvfms.f32 q11,q5,q3\nvfms.f32 q12,q6,q0\n"
        "vfms.f32 q13,q7,q1\nvfms.f32 q14,q8,q3\nvfms.f32 q15,q9,q0\n"
        ".endr\nsubs %0,%0,#1\nbne 1b\n"
        "vstmia %3,{d8-d15}\nvstmia %4,{d16-d31}"
        :"+&r"(loops):"r"(in),"r"(in+32),"r"(out),"r"(out+16)
        :"cc","memory","q0","q1","q2","q3","q4","q5","q6","q7",
          "q8","q9","q10","q11","q12","q13","q14","q15");
    return !memcmp(out,fp_test[k].answer,sizeof out);
}

// Each word is base+i*stride modulo 2^32. An odd multiplier is bijective,
// so a corrupt source cannot be hidden by the multiply. Generate the expected
// sequence by independent additions and OR differences (no XOR cancellation).
static int stream_checked(const uint32_t *restrict src,uint32_t *restrict dst,
                          uint32_t base,uint32_t stride,uint32_t add,uint32_t m){
    uint32x4_t diff=vdupq_n_u32(0),b=vdupq_n_u32(add),factor=vdupq_n_u32(m);
    uint32x4_t x0={base,base+stride,base+2*stride,base+3*stride};
    uint32x4_t x1=vaddq_u32(x0,vdupq_n_u32(4*stride));
    uint32x4_t x2=vaddq_u32(x0,vdupq_n_u32(8*stride));
    uint32x4_t x3=vaddq_u32(x1,vdupq_n_u32(8*stride));
    uint32x4_t step=vdupq_n_u32(16*stride);
    for(unsigned i=0;i<ST_WORDS;i+=16){
        __builtin_prefetch(src+i+128,0,3);
        uint32x4_t r0=vmlaq_u32(b,vld1q_u32(src+i),factor);
        uint32x4_t r1=vmlaq_u32(b,vld1q_u32(src+i+4),factor);
        uint32x4_t r2=vmlaq_u32(b,vld1q_u32(src+i+8),factor);
        uint32x4_t r3=vmlaq_u32(b,vld1q_u32(src+i+12),factor);
        vst1q_u32(dst+i,r0);vst1q_u32(dst+i+4,r1);
        vst1q_u32(dst+i+8,r2);vst1q_u32(dst+i+12,r3);
        uint32x4_t e0=vorrq_u32(veorq_u32(r0,x0),veorq_u32(r1,x1));
        uint32x4_t e1=vorrq_u32(veorq_u32(r2,x2),veorq_u32(r3,x3));
        diff=vorrq_u32(diff,vorrq_u32(e0,e1));
        x0=vaddq_u32(x0,step);x1=vaddq_u32(x1,step);
        x2=vaddq_u32(x2,step);x3=vaddq_u32(x3,step);
    }
    uint32x2_t e=vorr_u32(vget_low_u32(diff),vget_high_u32(diff));
    return !(vget_lane_u32(e,0)|vget_lane_u32(e,1));
}

int stress_round(StressLoad *s,unsigned pattern){
    s->memory_ns=s->fp_ns=0;
    if(!s->src || !s->dst)return ST_ALLOC;
    uint64_t begin=now_ns();
    uint32_t x=s->seed;
    x^=x<<13;x^=x>>17;x^=x<<5;
    const uint32_t m=0xd168aaadu;
    uint32_t base=s->base*m+x,stride=s->stride*m;
    if(!stream_checked(s->src,s->dst,base,stride,x,m))return ST_DATA;
    uint64_t split=now_ns();
    if(!fp_checked(pattern))return ST_FLOAT;
    uint64_t end=now_ns();
    // Publish only completed rounds. Each time includes its own comparison.
    s->memory_ns=split-begin;
    s->fp_ns=end-split;
    s->base=base;s->stride=stride;s->seed=x;
    uint32_t *tmp=s->src;s->src=s->dst;s->dst=tmp;
    return ST_OK;
}
