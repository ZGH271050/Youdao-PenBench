// Fixed targets for the matched S6 Pro. User text, preference files and
// state packets are never interpreted as PLL values or arbitrary commands.
#pragma once
#include <stdint.h>
#include <string.h>
enum { STOCK_MHZ=1000, DEFAULT_MHZ=1200, LAST_MHZ=1400, STEP_MHZ=25 };
typedef struct { int mhz; uint32_t csr; const char *action; } FullRate;
static const FullRate full_rates[]={
    {1025, 0x07528101u, "full-1025"},
    {1050, 0x07548101u, "full-1050"},
    {1075, 0x07568101u, "full-1075"},
    {1100, 0x07588101u, "full-1100"},
    {1125, 0x075a8101u, "full-1125"},
    {1150, 0x075c8101u, "full-1150"},
    {1175, 0x075e8101u, "full-1175"},
    {1200, 0x07608101u, "enable"},
    {1225, 0x07628101u, "confirmed-1225"},
    {1250, 0x07648101u, "confirmed-1250"},
    {1275, 0x07668101u, "confirmed-1275"},
    {1300, 0x07688101u, "confirmed-1300"},
    {1325, 0x076a8101u, "confirmed-1325"},
    {1350, 0x076c8101u, "confirmed-1350"},
    {1375, 0x076e8101u, "confirmed-1375"},
    {1400, 0x07708101u, "confirmed-1400"},
};
enum { RATE_COUNT=sizeof full_rates/sizeof *full_rates };
_Static_assert(RATE_COUNT==16 && STOCK_MHZ+STEP_MHZ*RATE_COUNT==LAST_MHZ,"selector grid");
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
static inline int allowed_full(int mhz,int confirmed){
    return full_rate(mhz) && (mhz<=DEFAULT_MHZ || confirmed==mhz);
}
