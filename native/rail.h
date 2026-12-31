// One always-on AXP2101 output, using the kernel virtual consumer only.
// All values here are in microvolts unless the variable says mv.
#pragma once
#include "rates.h"
enum { BASE_UV=DEFAULT_MV*1000, REQ_MIN, REQ_MAX };
typedef struct {int lo,hi,uv,enabled;} Rail;
static Rail read_rail(void);
static int rail_identity(void);
static int rail_unused(void);
static int rail_clock_safe(void);
static int write_rail(int field,int value);
static int exact_rail(Rail r,int lo,int hi,int uv){
    return r.enabled && r.lo==lo && r.hi==hi && r.uv==uv;
}
static int free_rail(void){
    return rail_identity() && rail_unused() && exact_rail(read_rail(),0,0,BASE_UV);
}
static int taken_rail(int mv){
    int target=mv*1000;
    return mv>DEFAULT_MV && valid_mv(mv) && exact_rail(read_rail(),target,target,target);
}
static int acquire_rail(int mv){
    if(!valid_mv(mv) || mv==DEFAULT_MV || !rail_clock_safe() || !free_rail())return 0;
    int target=mv*1000;
    // Start with an exact request for the stock setting. Expand only the
    // upper bound, check the selector, then commit the new lower bound.
    if(!write_rail(REQ_MAX,BASE_UV) || !exact_rail(read_rail(),0,BASE_UV,BASE_UV))return 0;
    if(!write_rail(REQ_MIN,BASE_UV) || !exact_rail(read_rail(),BASE_UV,BASE_UV,BASE_UV))return 0;
    if(!write_rail(REQ_MAX,target) || !exact_rail(read_rail(),BASE_UV,target,BASE_UV))return 0;
    return write_rail(REQ_MIN,target) && taken_rail(mv);
}
// Idempotent recovery also covers a signal, failed readback, or worker death
// between two sysfs writes. Never remove another consumer's unknown settings.
static int release_rail(int mv){
    if(!valid_mv(mv) || mv==DEFAULT_MV || !rail_clock_safe() || !rail_identity())return 0;
    int target=mv*1000;
    Rail r=read_rail();
    if(exact_rail(r,0,0,BASE_UV))return rail_unused();
    if(exact_rail(r,target,target,target) || exact_rail(r,target,target,BASE_UV)){
        if(!write_rail(REQ_MIN,BASE_UV))return 0;
        r=read_rail();
    }
    if(exact_rail(r,BASE_UV,target,BASE_UV) || exact_rail(r,BASE_UV,target,target) ||
       exact_rail(r,BASE_UV,BASE_UV,target)){
        if(!write_rail(REQ_MAX,BASE_UV))return 0;
        r=read_rail();
    }
    if(exact_rail(r,BASE_UV,BASE_UV,BASE_UV)){
        if(!write_rail(REQ_MIN,0))return 0;
        r=read_rail();
    }
    if(!exact_rail(r,0,BASE_UV,BASE_UV) || !write_rail(REQ_MAX,0))return 0;
    return free_rail();
}
