#pragma once
#include <stdint.h>
enum { INT32_ADD, SIMD_FP, COPY, CHASE, BLEND, SCALE, COUNT, ALL=(1<<COUNT)-1, N=5 };
typedef struct {
    uint32_t *a,*b, cursor;
    int id;
} Kernel;
typedef struct {
    double sample[N],median,best;
} Result;
uint64_t now_ns(void);
int prepare(Kernel *k,int id);
double measure(Kernel *k,int ms);
void finish(Kernel *k);
void summarize(Result *r,int id);
int temperature(void);
