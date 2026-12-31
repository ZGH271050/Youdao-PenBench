#pragma once
#include <stdint.h>
// Count only press/release for the dedicated scan key. No touch samples,
// user text, filenames, camera data, or per-app logs enter this state machine.
enum { SCAN_GRACE=160, LAMP_TIMEOUT=720, SCAN_FLOOR=1300,
       SCAN_BUSY_TAIL=450, SCAN_TAIL_LIMIT=9000, BURST_LIMIT=18000, REST_MIN=500 };
typedef struct {
    uint64_t start,released,busy_until,last_end;
    int active,down;
} Scan;
static void scan_key(Scan *s,uint64_t now,int val){
    // Do not change the clock or run frequency probes on first contact.
    if(val==1 && !s->down){s->down=1;s->released=0;}
    if(val==0 && s->down){
        s->down=0;s->released=now;
        if(s->active)s->busy_until=now+SCAN_FLOOR;
    }
}
static int scan_ready(Scan *s,uint64_t now,int lamp_idle){
    if(s->active || s->down || !s->released || now-s->released<SCAN_GRACE)return 0;
    if(now-s->released>LAMP_TIMEOUT){s->released=0;return 0;}
    if(!lamp_idle || (s->last_end && now-s->last_end<REST_MIN))return 0;
    s->start=now;s->busy_until=now+SCAN_FLOOR;s->active=1;return 1;
}
static int scan_due(Scan *s,uint64_t now,int busy){
    if(!s->active)return 0;
    if(now-s->start>=BURST_LIMIT)return 1;
    if(!s->released)return 0;
    if(now-s->released>=SCAN_TAIL_LIMIT)return 1;
    if(busy && s->busy_until<now+SCAN_BUSY_TAIL)s->busy_until=now+SCAN_BUSY_TAIL;
    return now>=s->busy_until;
}
static void scan_end(Scan *s,uint64_t now){
    s->active=0;s->last_end=now;s->released=0;
}
