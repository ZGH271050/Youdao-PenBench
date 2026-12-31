#pragma once
#include "rates.h"
// Application stop temperatures, in degrees Celsius. Do not program the PMIC.
enum { OC_SOC_C=75, OC_BAT_C=45 };
enum { B_OK, B_UNSUPPORTED, B_HOT, B_SENSOR, B_COOLING, B_POWER, B_FAIL, B_RECOVER, B_REMOVED, B_INTERRUPTED, B_NO_KEY, B_BATTERY, B_RATE, B_PLL, B_PATH, B_LAST=B_PATH };
enum { M_OFF, M_MANUAL, M_SCAN };
// Preserve 1..3 for 1.5. Other commands encode a checked table index.
// A damaged command must stop the session, never select another target.
enum { CMD_STOP=1, CMD_FULL, CMD_DYNAMIC };
static inline int full_command(int mhz,int confirmed){
    if(!allowed_full(mhz,confirmed))return 0;
    if(mhz==DEFAULT_MHZ)return CMD_FULL;
    int i=(int)(full_rate(mhz)-full_rates);
    return (mhz>DEFAULT_MHZ?0x46480000:0x464c0000)|(i<<8)|(i^255);
}
static inline int command_mhz(int command){
    if(command==CMD_FULL)return DEFAULT_MHZ;
    int i=((unsigned)command>>8)&255;
    if(i>=RATE_COUNT)return 0;
    int mhz=full_rates[i].mhz;
    return full_command(mhz,mhz)==command?mhz:0;
}
static inline int handoff(int automatic,int command){
    return command_mhz(command)?M_MANUAL:!automatic && command==CMD_DYNAMIC?M_SCAN:M_OFF;
}
typedef struct {int mhz, reason, busy, guarded, degrees, mode, scans, last_ms, target;} Boost;
void boost_refresh(Boost *b);
int boost_request(Boost *b,int next,int mhz,int confirmed);
int boost_preference(void);
int boost_save(int mhz);
int asset_launch(const char *name,const char *action);
