// Only in the ARM probe. Inject failures at the allocator and FP output boundary,
// never in the installed code, OS memory or another process.
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdio.h>
#include "stress.h"
#undef NDEBUG
#include <assert.h>

int stress_fail_alloc,stress_flip_fp=-1;
static int test_allocate(void **p,size_t alignment,size_t size){
    if(stress_fail_alloc && !--stress_fail_alloc)return ENOMEM;
    return posix_memalign(p,alignment,size);
}
static int test_compare(const void *p,const void *q,size_t n){
    if(stress_flip_fp<0)return memcmp(p,q,n);
    uint32_t values[48];
    assert(n==sizeof values && stress_flip_fp<48);
    memcpy(values,p,n);
    values[stress_flip_fp]^=1u<<(stress_flip_fp%32);
    return memcmp(values,q,n);
}
#define posix_memalign test_allocate
#define memcmp test_compare
#include "../native/stress.c"
#undef memcmp
#undef posix_memalign

void stress_kernel_checks(void){
    StressLoad s={0};
    assert(stress_round(&s,0)==ST_ALLOC);
    for(int i=1;i<=2;i++){
        stress_fail_alloc=i;
        assert(!stress_prepare(&s) && !s.src && !s.dst);
    }
    assert(stress_prepare(&s));
    assert(!((uintptr_t)s.src&63) && !((uintptr_t)s.dst&63) && s.src!=s.dst);
    for(unsigned k=0;k<8;k++){
        uint32_t *prev=s.src;
        assert(stress_round(&s,k)==ST_OK && s.dst==prev && (s.stride&1));
        assert(s.memory_ns && s.fp_ns);
        for(unsigned i=0;i<ST_WORDS;i++)assert(s.src[i]==s.base+s.stride*i);
    }
    const unsigned positions[]={0,1,2,3,4,7,8,11,12,15,16,ST_WORDS/2+13,ST_WORDS-2,ST_WORDS-1};
    for(unsigned j=0;j<sizeof positions/sizeof *positions;j++){
        uint32_t *word=s.src+positions[j],bit=1u<<((j*13)%32);
        *word^=bit;
        assert(stress_round(&s,j)==ST_DATA && !s.memory_ns && !s.fp_ns);
        *word^=bit;
    }
    s.src[0]^=0x80000000u;s.src[16]^=0x80000000u;
    assert(stress_round(&s,1)==ST_DATA); // Equal errors in one lane must not cancel.
    stress_release(&s);stress_release(&s);
    assert(!s.src && !s.dst);
    for(unsigned pat=0;pat<2;pat++){
        assert(fp_checked(pat));
        for(int i=0;i<48;i++){stress_flip_fp=i;assert(!fp_checked(pat));}
        stress_flip_fp=-1;
    }
    puts("OK: 8 checked streams, 14 word errors + two matching bit flips, 96 FP errors, both allocations, cleanup");
}
