#pragma once
#include <stdint.h>

enum { ST_MIXED, ST_CLASSIC };
enum { ST_OK, ST_NO_TEMP, ST_SOC, ST_DARK, ST_HIDE, ST_PEN, ST_BATTERY,
       ST_ALLOC, ST_DATA, ST_FLOAT };
enum { ST_BYTES=2*1024*1024, ST_WORDS=ST_BYTES/4, ST_FP_OPS=1179648 };
typedef struct {
    uint32_t *src,*dst;
    uint32_t base,stride,seed;
    uint64_t memory_ns,fp_ns;
} StressLoad;
int stress_prepare(StressLoad *load);
void stress_release(StressLoad *load);
int stress_round(StressLoad *load,unsigned pattern);
