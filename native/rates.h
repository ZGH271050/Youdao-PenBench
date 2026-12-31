// Fixed targets for the matched S6 Pro. User text, preference files and
// state packets are never interpreted as PLL values or arbitrary commands.
#pragma once
#include <stdint.h>
#include <string.h>
// The first tile is a stop shortcut. Never turn stock into a boost target.
enum { STOCK_MHZ=1000, DEFAULT_MHZ=1200, LAST_MHZ=1600, DEFAULT_SLOT=1 };
typedef struct { int mhz; uint32_t csr; const char *action; } FullRate;
static const FullRate full_rates[]={
    {1100, 0x07588101u, "full-1100"},
    {1200, 0x07608101u, "enable"},
    {1300, 0x07688101u, "confirmed-1300"},
    {1350, 0x076c8101u, "confirmed-1350"},
    {1400, 0x07708101u, "confirmed-1400"},
    {1450, 0x07748101u, "confirmed-1450"},
    {1500, 0x07788101u, "confirmed-1500"},
    {1550, 0x077c8101u, "confirmed-1550"},
    {1600, 0x07808101u, "confirmed-1600"},
};
enum { RATE_COUNT=sizeof full_rates/sizeof *full_rates };
_Static_assert(RATE_COUNT==9 && DEFAULT_SLOT<RATE_COUNT,"selector grid");
static inline const FullRate *full_rate(int mhz){
    for(int i=0;i<RATE_COUNT;i++)if(full_rates[i].mhz==mhz)return full_rates+i;
    return NULL;
}
static inline const FullRate *full_action(const char *action){
    for(int i=0;i<RATE_COUNT;i++)if(!strcmp(action,full_rates[i].action))return full_rates+i;
    return NULL;
}
static inline int full_mhz(uint32_t csr){
    for(int i=0;i<RATE_COUNT;i++)if(full_rates[i].csr==csr)return full_rates[i].mhz;
    return 0;
}
// Only DCDC2 setpoints in 10 mV increments. No implied CPU voltage rating.
enum { DEFAULT_MV=900, LAST_MV=1000, MV_STEP=10, MV_COUNT=(LAST_MV-DEFAULT_MV)/MV_STEP+1 };
static inline int valid_mv(int mv){
    return mv>=DEFAULT_MV && mv<=LAST_MV && mv%MV_STEP==0;
}
static inline int needs_confirm(int mhz,int mv){
    return mhz>DEFAULT_MHZ || mv!=DEFAULT_MV;
}
// Confirmation covers the exact pair. All selectable frequencies use
// the user's voltage without a floor, interpolation, or an automatic retry.
static inline int confirm_pair(int mhz,int mv){
    return full_rate(mhz) && valid_mv(mv)?((mhz<<16)|mv):0;
}
static inline int allowed_full(int mhz,int mv,int confirmed){
    int pair=confirm_pair(mhz,mv);
    return pair && (confirmed==pair || (!confirmed && !needs_confirm(mhz,mv)));
}
