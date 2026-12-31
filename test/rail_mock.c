// Run the production policy against an in-memory virtual consumer. Never opens
// a file or makes a hardware call. Also builds on Windows with the host Zig.
#include <stdio.h>
#include "../native/rail.h"
#undef NDEBUG
#include <assert.h>
static Rail f;
static int expected,stock,writes,reject,lost,hold_selector,reads,bad_read,prefer_old,external,identity;
static int rail_identity(void){return identity;}
static int rail_unused(void){return !external && (!f.lo || !f.hi);}
static int rail_clock_safe(void){return stock;}
static Rail read_rail(void){
    if(++reads==bad_read)return (Rail){-1,-1,-1,0};
    return f;
}
static int write_rail(int bound,int uv){
    assert(stock && identity && !external && f.enabled);
    assert(!uv || uv==BASE_UV || uv==expected);
    if(++writes==reject)return 0;
    if(writes==lost)return 1;
    if(bound==REQ_MIN)f.lo=uv;
    else{assert(bound==REQ_MAX);f.hi=uv;}
    if(f.lo && f.hi){
        assert(f.lo<=f.hi);
        if(writes!=hold_selector && (!prefer_old || f.lo==f.hi))f.uv=f.lo;
    }
    assert(f.uv==BASE_UV || f.uv==expected);
    return 1;
}
static void reset(void){
    f=(Rail){0,0,BASE_UV,1};
    external=writes=reject=lost=hold_selector=bad_read=reads=0;identity=stock=1;
}
int main(void){
    int tests=0;
    for(prefer_old=0;prefer_old<=1;prefer_old++)for(int mv=910;mv<=LAST_MV;mv+=10){
        expected=mv*1000;
        reset();assert(acquire_rail(mv) && taken_rail(mv) && writes==4);
        stock=0;assert(!release_rail(mv) && writes==4 && taken_rail(mv));
        stock=1;assert(release_rail(mv) && free_rail() && writes==8);
        int last=reads;
        for(int kind=0;kind<4;kind++)for(int at=1;at<=(kind==3?last:8);at++){
            reset();
            if(kind==0)reject=at;
            if(kind==1)lost=at;
            if(kind==2)hold_selector=at;
            if(kind==3)bad_read=at;
            int armed=acquire_rail(mv);
            if(armed)assert(exact_rail(f,expected,expected,expected));
            int ok=0;
            for(int i=0;i<3 && !ok;i++)ok=release_rail(mv);
            assert(ok && exact_rail(f,0,0,BASE_UV));tests++;
        }
        reset();external=1;assert(!acquire_rail(mv) && !writes);
        reset();identity=0;assert(!acquire_rail(mv) && !writes);
        reset();stock=0;assert(!acquire_rail(mv) && !writes);
        reset();f.hi=905000;assert(!acquire_rail(mv) && !release_rail(mv) && !writes);
        reset();f.uv=890000;assert(!acquire_rail(mv) && !release_rail(mv) && !writes);
        reset();f.enabled=0;assert(!acquire_rail(mv) && !release_rail(mv) && !writes);
        reset();f.hi=f.lo=f.uv=mv==910?920000:910000;
        assert(!acquire_rail(mv) && !release_rail(mv) && !writes);
    }
    reset();
    for(int mv=0;mv<1600;mv++)if(!valid_mv(mv) || mv==DEFAULT_MV){
        assert(!acquire_rail(mv) && !release_rail(mv) && !writes);
    }
    printf("OK: %d simulated rail faults, both selection policies, all ten raised voltages, stock-first rollback, rejected invalid/foreign states\n",tests);
    return 0;
}
