#pragma once
#include "rates.h"
#include <stdio.h>
// Application stop temperatures. System thermal and charger limits are independent.
enum { OC_SOC_C=75, OC_BAT_C=45 };
enum { B_OK, B_UNSUPPORTED, B_HOT, B_SENSOR, B_COOLING, B_POWER, B_FAIL, B_RECOVER, B_REMOVED, B_INTERRUPTED, B_NO_KEY, B_BATTERY, B_RATE, B_PLL, B_PATH, B_LAST=B_PATH };
enum { M_OFF, M_MANUAL, M_SCAN };
// Never reinterpret indices from an older frequency grid (1.7.x used 0x5047).
// A single word carries both indices and the complemented byte.
enum { CMD_STOP=1, CMD_FULL, CMD_DYNAMIC };
_Static_assert(RATE_COUNT*MV_COUNT<=256,"pair encoding");
static inline int full_command(int mhz,int mv,int confirmed){
    if(!allowed_full(mhz,mv,confirmed))return 0;
    if(mhz==DEFAULT_MHZ && mv==DEFAULT_MV)return CMD_FULL;
    int i=(int)(full_rate(mhz)-full_rates)+RATE_COUNT*((mv-DEFAULT_MV)/MV_STEP);
    return 0x50480000|(i<<8)|(i^255);
}
static inline int command_mhz(int command,int *mv){
    if(command==CMD_FULL){*mv=DEFAULT_MV;return DEFAULT_MHZ;}
    int i=((unsigned)command>>8)&255;
    if(!command || i>=RATE_COUNT*MV_COUNT)return 0;
    int mhz=full_rates[i%RATE_COUNT].mhz,v=DEFAULT_MV+(i/RATE_COUNT)*MV_STEP;
    if(full_command(mhz,v,confirm_pair(mhz,v))!=command)return 0;
    *mv=v;return mhz;
}
static inline int handoff(int automatic,int command){
    int mv;
    return command_mhz(command,&mv)?M_MANUAL:!automatic && command==CMD_DYNAMIC?M_SCAN:M_OFF;
}
// The executable accepts only exact strings generated from the fixed tables.
// There is no free-form voltage, hardware address, or shell input.
enum { ACTION_SIZE=36 };
static inline const char *full_launch(char name[ACTION_SIZE],int mhz,int mv){
    const FullRate *r=full_rate(mhz);
    if(!r || !valid_mv(mv))return NULL;
    if(mv==DEFAULT_MV)return r->action;
    snprintf(name,ACTION_SIZE,"confirmed-%d-%dmV",mhz,mv);
    return name;
}
static inline const FullRate *launch_pair(const char *action,int *mv){
    const FullRate *r=full_action(action);
    if(r){*mv=DEFAULT_MV;return r;}
    char name[ACTION_SIZE];
    for(int i=0;i<RATE_COUNT;i++)for(int v=DEFAULT_MV+MV_STEP;v<=LAST_MV;v+=MV_STEP){
        const char *candidate=full_launch(name,full_rates[i].mhz,v);
        if(candidate && !strcmp(action,candidate)){*mv=v;return full_rates+i;}
    }
    return NULL;
}
typedef struct {int mhz, reason, busy, guarded, degrees, mode, scans, last_ms, target, mv, orphan;} Boost;
void boost_refresh(Boost *b);
int boost_request(Boost *b,int next,int mhz,int mv,int confirmed);
int boost_preference(int *mv);
int boost_save(int mhz,int mv);
int asset_launch(const char *name,const char *action);
