#pragma once
#include "bench.h"
#include "draw.h"
#include "boost.h"
#include "textwork.h"
#include "penkey.h"
#include "video.h"
#include "stress.h"
enum { HOME, RUN, REPORT, DETAIL, STRESS, TOOLS, TEXT_TEST, VIDEO_SETUP, FREQ_PICK, VOLT_PICK, FREQ_CONFIRM };
enum { READY, ACTIVE, PAUSED, DONE };
enum { BOTH_CHARTS, MEMORY_CHART, FLOAT_CHART };
typedef struct {
    uint64_t elapsed,window;
    double acc,work,rate,high,history[60];
} StressMeter;
typedef struct {
    int state,mode,reason,temp,battery,initial,peak,blocks,points,focus;
    uint64_t elapsed,rounds;
    StressLoad load;
    StressMeter memory,fp;
} Stress;
typedef struct {
    unsigned signature,mask,ms;
    int start_temp,end_temp;
    Result item[COUNT];
    double before[COUNT];
} Report;
typedef struct {
    int view,selection,idx,round,detail,notice;
    int top,left,right;
    int choice,edit,from,prev_mode,prev_mhz;
    int choice_mv,edit_mv,draft_mv,prev_mv,confirm_target;
    int live_soc,live_battery; // Tenths of a degree on the confirmation screen, -1 if missing.
    uint64_t confirm_after;
    Stress stress;
    PenWatch watch;
    Video video;
    Boost boost;
    TextJob text;
    int run_mhz;
    Kernel job;
    Report last,run;
    uint64_t start;
} Screen;
void open_screen(Screen *u);
void stop(Screen *u);
void step(Screen *u);
int tap(Screen *u,int x,int y);
int confirm_tick(Screen *u);
int confirm_temperatures(Screen *u,int soc_raw,int battery_raw);
void draw(Surface s,Screen *u);
void update_home(Surface s,Screen *u);
