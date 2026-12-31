// ARM regression checks. Replace the temperature input only in this test binary.
#include "bench.h"
#include "screen.h"
#include "thermal.h"
#include <stdio.h>
#undef NDEBUG
#include <assert.h>
static int temp=420;
static int fake_battery=3100,fake_bl=51,fake_power,raw_soc=-1;
static int test_sensor(const char *path){
    if(!strcmp(path,PB_SOC_TEMP))return raw_soc>=0?raw_soc:temp*100;
    if(!strcmp(path,PB_BAT_TEMP))return fake_battery;
    if(!strcmp(path,"/sys/class/backlight/backlight/actual_brightness"))return fake_bl;
    assert(!strcmp(path,"/sys/class/backlight/backlight/bl_power"));
    return fake_power;
}
static int simulated(void){return temp;}
#define temperature simulated
#define read_thermal test_sensor
#include "../native/screen.c"
#undef temperature
#undef read_thermal
static int pref=DEFAULT_MHZ,saved_mv=DEFAULT_MV,requests,next_refresh_mode=-1;
int boost_preference(int *mv){*mv=saved_mv;return pref;}
int boost_save(int mhz,int mv){assert(confirm_pair(mhz,mv));pref=mhz;saved_mv=mv;return 1;}
void boost_refresh(Boost *b){
    if(next_refresh_mode>=0){b->mode=next_refresh_mode;next_refresh_mode=-1;}
    if(b->mode!=M_MANUAL)b->mhz=STOCK_MHZ;
    else if(!full_rate(b->mhz))b->mhz=DEFAULT_MHZ;
    if(b->mode!=M_MANUAL || !b->mv)b->mv=DEFAULT_MV;
    b->guarded=b->mode!=M_OFF;
}
int boost_request(Boost *b,int next,int mhz,int mv,int confirmed){
    if(next==M_MANUAL)assert(allowed_full(mhz,mv,confirmed));
    else if(next==M_SCAN)assert(mhz==DEFAULT_MHZ && mv==DEFAULT_MV && !confirmed);
    else assert(next==M_OFF && mhz==STOCK_MHZ && mv==DEFAULT_MV && !confirmed);
    requests++;b->mode=next;b->mhz=mhz;b->mv=mv;boost_refresh(b);
    return 1;
}
void video_refresh(Video *v){v->error=0;}
void video_choose(Video *v,int mode){v->mode=mode;}
void text_refresh(TextJob *j){(void)j;}
void text_stop(TextJob *j){if(j->data.state==JOB_WORK)j->data.state=JOB_CANCEL;}
void text_begin(TextJob *j,int kind){j->data=(TextState){.kind=kind,.state=JOB_WORK};}
#include "../native/scan.h"
static void scan_checks(void){
    Scan s={0};
    scan_key(&s,500,2);scan_key(&s,550,0);assert(!s.released);
    scan_key(&s,600,1);scan_key(&s,650,1);scan_key(&s,701,2);
    assert(s.down && !scan_ready(&s,900,1));
    scan_key(&s,900,0);
    assert(!scan_ready(&s,1059,1) && !scan_ready(&s,1060,0));
    assert(scan_ready(&s,1061,1));
    assert(!scan_due(&s,2360,0) && scan_due(&s,2361,0));
    assert(!scan_due(&s,2362,1) && !scan_due(&s,2811,0) && scan_due(&s,2812,0));
    scan_key(&s,2820,1);assert(!scan_due(&s,2900,0));
    scan_key(&s,3000,0);assert(!scan_due(&s,11999,1) && scan_due(&s,12000,1));
    scan_end(&s,12000);
    scan_key(&s,12100,1);scan_key(&s,12210,0);
    assert(!scan_ready(&s,12390,1) && scan_ready(&s,12500,1));
    scan_key(&s,12800,1);
    assert(!scan_due(&s,30499,1) && scan_due(&s,30500,1));
    scan_end(&s,30500);
    scan_key(&s,31600,0);assert(!scan_ready(&s,32100,0) && !scan_ready(&s,32321,1) && !s.released);
    PenEvent hit[]={{0,0,EV_KEY,139,1},{0,0,EV_KEY,212,2},{0,0,EV_KEY,212,0},{0,0,EV_KEY,212,1}};
    assert(!pen_event(hit,3)&&pen_event(hit,4));
    hit[3]=(PenEvent){0,0,EV_SYN,SYN_DROPPED,0};assert(pen_event(hit,4));
    int pipefd[2];assert(!pipe(pipefd));
    PenEvent physical={0,0,EV_KEY,212,1};
    Screen running={.view=RUN,.selection=ALL,.watch={.ref=pipefd[0]+1}};
    assert(write(pipefd[1],&physical,sizeof physical)==sizeof physical);
    step(&running);close(pipefd[1]);
    assert(running.view==HOME && !running.last.mask && running.notice==7 && !running.watch.ref);
    assert(!pipe(pipefd));
    Screen load={.view=STRESS,.stress={.state=ACTIVE},.watch={.ref=pipefd[0]+1}};
    assert(write(pipefd[1],&physical,sizeof physical)==sizeof physical);
    step(&load);close(pipefd[1]);
    assert(load.stress.state==PAUSED && load.stress.reason==5 && !load.watch.ref);
    Screen u={.selection=ALL,.left=8,.right=552};
    tap(&u,350,140);assert(u.view==TOOLS);
    tap(&u,334,18);assert(u.view==VIDEO_SETUP);
    tap(&u,461,91);assert(u.video.mode==VIDEO_SPEED);
    tap(&u,284,91);assert(u.video.mode==VIDEO_BALANCED);
    tap(&u,88,91);assert(u.video.mode==VIDEO_ORIGINAL);
    tap(&u,22,17);assert(u.view==TOOLS);
    tap(&u,90,70);assert(u.boost.mode==M_SCAN);
    tap(&u,90,70);assert(u.boost.mode==M_OFF);
    u.boost.mode=M_MANUAL;tap(&u,90,70);assert(u.boost.mode==M_SCAN);
    u.boost.mode=M_OFF;
    tap(&u,280,70);assert(u.text.data.state==JOB_WORK && u.text.data.kind==TXT_WARM);
    tap(&u,90,70);assert(u.boost.mode==M_OFF);
    tap(&u,470,70);assert(u.view==TOOLS);
    tap(&u,280,70);assert(u.text.data.state==JOB_CANCEL);
    tap(&u,470,70);assert(u.view==TEXT_TEST && u.text.data.kind==TXT_TRANSLATE);
    tap(&u,492,16);assert(u.text.data.state==JOB_CANCEL);
    tap(&u,492,16);assert(u.text.data.state==JOB_WORK);
    stop(&u);assert(u.view==HOME && u.text.data.state==JOB_CANCEL);
    u.top=1;u.left=244;tap(&u,432,24);assert(u.view==TOOLS);
    tap(&u,25,72);assert(u.view==HOME);
    int spans[][2]={{8,552},{180,552},{244,552},{8,380},{8,316}};
    for(int up=0;up<2;up++)for(int j=0;j<5;j++){
        Screen c={.top=up,.left=spans[j][0],.right=spans[j][1],.selection=ALL};
        HomeRow r=home_row(&c);int y=up?25:140;
        assert(r.full_w>=70 && r.dyn_w>=65 && r.choose_w>=34 && r.tool_w>=59 && r.test_w>=63);
        tap(&c,r.full+r.full_w/2,y);assert(c.boost.mode==M_MANUAL && c.boost.mhz==1200);
        tap(&c,r.dynamic+r.dyn_w/2,y);assert(c.boost.mode==M_SCAN && c.boost.mhz==1000);
        tap(&c,r.dynamic,y);assert(c.boost.mode==M_OFF);
        tap(&c,r.dynamic-2,y);assert(c.boost.mode==M_OFF && c.view==HOME);
        tap(&c,r.dynamic+3,y);tap(&c,r.full,y);assert(c.boost.mode==M_MANUAL);
        tap(&c,r.full+1,y);assert(c.boost.mode==M_OFF);
        tap(&c,r.tools+2,y);assert(c.view==TOOLS);
        tap(&c,20,up?74:17);assert(c.view==HOME);
        tap(&c,r.test+2,y);assert(c.view==RUN && c.run.mask==ALL);stop(&c);
    }
    puts("OK: full and dynamic on home, mutually exclusive, off, gaps, tools, test, 10 layouts");
    puts("OK: contact and LED wait, cutoff, busy tail, repeated scans, cooldown, video modes, quick cancel, priority over stress and runs, overlay");
}
static void select_rate(Screen *u,int i){
    assert(u->view==FREQ_PICK && i>=-1 && i<RATE_COUNT);
    int col=(i+1)%COLS,row=(i+1)/COLS,prev=u->edit_mv;
    int x=CHIP_X+col*CHIP_DX+CHIP_W/2,y=CHIP_Y+row*CHIP_DY+CHIP_H/2;
    tap(u,x,y+(u->top?55:0));assert(u->edit==(i<0?STOCK_MHZ:full_rates[i].mhz));
    assert(u->edit_mv==prev);
}
static void select_volt(Screen *u,int mv){
    assert(u->view==VOLT_PICK && valid_mv(mv));
    Tile t=volt_tile((mv-DEFAULT_MV)/MV_STEP);
    tap(u,t.x+t.w/2,t.y+t.h/2+55*u->top);
}
static void grid_checks(void){
    // Compare each pixel with independent rectangles, including all empty gaps.
    for(int y=0;y<H;y++)for(int x=0;x<W;x++){
        int want=-1,volts=0;
        if(10<=x && x<95 && 40<=y && y<114)volts=900;
        for(int i=0;i<10;i++){
            int x0=10+109*(i%5),y0=40+39*(i/5),v0=101+91*(i%5);
            if(y0<=y && y<y0+35){
                if(x0<=x && x<x0+104)want=i;
                if(v0<=x && x<v0+85)volts=910+10*i;
            }
        }
        assert(chip_at(x,y)==want && volt_at(x,y)==volts);
    }
    puts("OK: all 95200 hit positions on each picker including gaps, two rows and full-height stock tile");
}
static void stock_checks(void){
    int spans[][2]={{8,552},{180,552},{244,552},{8,380},{8,316}};
    for(int up=0;up<2;up++)for(int j=0;j<5;j++)for(int mode=M_OFF;mode<=M_SCAN;mode++){
        Screen u={.left=spans[j][0],.right=spans[j][1],.top=up,.selection=ALL,.choice=1600,.choice_mv=1000,
            .boost={.mode=mode,.mhz=1600,.mv=1000}};
        int n=requests,y=up?26:141;
        HomeRow r=home_row(&u);
        boost_refresh(&u.boost);
        tap(&u,r.choose+4,y);select_rate(&u,-1);
        tap(&u,volt_left(&u)+10,y);
        assert(u.view==FREQ_PICK && u.edit==1000 && requests==n && u.boost.mode==mode);
        tap(&u,21,17+55*up);
        assert(u.view==HOME && requests==n && u.boost.mode==mode);
        tap(&u,r.choose+4,y);select_rate(&u,-1);tap(&u,u.right-5,y);
        assert(requests==n+(mode!=M_OFF) && u.boost.mode==M_OFF && u.view==HOME);
        assert(u.boost.mhz==1000 && u.boost.mv==900 && u.choice==1600 && u.choice_mv==1000);
        // Display still shows Off. The worker changes mode during the
        // subsequent tap's status refresh, before a stop can be submitted.
        tap(&u,r.choose+4,y);select_rate(&u,-1);next_refresh_mode=M_SCAN;
        tap(&u,u.right-5,y);
        assert(u.view==HOME && u.notice==9 && u.boost.mode==M_SCAN && requests==n+(mode!=M_OFF));
    }
    puts("OK: stock tile only stops the selected mode, cannot launch, handles stale mode, preserves saved target");
}
static void rate_checks(void){
    int spans[][2]={{8,552},{180,552},{244,552},{8,380},{8,316}};
    for(int up=0;up<=1;up++)for(int j=0;j<5;j++){
        Screen u={.left=spans[j][0],.right=spans[j][1],.selection=ALL,.top=up,.choice=1200};
        HomeRow r=home_row(&u);
        int y=up?25:140,back=up?72:17,x=u.right-30,open=r.choose+r.choose_w/2,sw=r.full+r.full_w/2;
        boost_refresh(&u.boost);
        int init=requests;
        tap(&u,open,y);assert(u.view==FREQ_PICK && u.edit==1200);
        select_rate(&u,RATE_COUNT-1);
        tap(&u,200,back);assert(u.edit==1200);
        tap(&u,CHIP_X+CHIP_W,CHIP_Y+4+55*up);assert(u.edit==1200);
        select_rate(&u,RATE_COUNT-1);tap(&u,21,back);assert(u.view==HOME && u.choice==1200 && requests==init);
        for(int i=0;i<RATE_COUNT;i++){
            int mhz=full_rates[i].mhz;
            int n=requests;
            tap(&u,open,y);select_rate(&u,i);
            if(mhz==1600){
                tap(&u,volt_left(&u)+10,y);assert(u.view==VOLT_PICK && u.draft_mv==900);
                select_volt(&u,1000);tap(&u,x,y);
            }
            tap(&u,x,y);
            assert(u.view==HOME && u.choice==mhz && pref==mhz && u.boost.mhz==1000 && n==requests);
            tap(&u,sw,y);
            if(mhz>1200){
                assert(u.view==FREQ_CONFIRM && u.confirm_after && u.edit==mhz && requests==n);
                tap(&u,x,y);assert(requests==n && u.view==FREQ_CONFIRM);
                tap(&u,u.left+10,y);assert(u.view==HOME && requests==n);
                tap(&u,sw,y);assert(u.view==FREQ_CONFIRM);stop(&u);
                assert(!u.confirm_after && !u.edit && u.view==HOME && requests==n);
                tap(&u,sw,y);u.confirm_after=1;assert(confirm_tick(&u));tap(&u,x,y);
            }
            assert(u.boost.mode==M_MANUAL && u.boost.mhz==mhz && requests==n+1);
            // Turning off never requires confirmation.
            tap(&u,sw,y);assert(u.boost.mode==M_OFF && u.view==HOME && u.boost.mhz==1000);
            tap(&u,r.dynamic+18,y);assert(u.boost.mode==M_SCAN);
            tap(&u,sw,y);
            if(mhz>1200){
                assert(u.boost.mode==M_SCAN && u.view==FREQ_CONFIRM);
                u.confirm_after=1;assert(confirm_tick(&u));tap(&u,x,y);
            }
            assert(u.boost.mode==M_MANUAL && u.boost.mhz==mhz);
            tap(&u,open,y);select_rate(&u,mhz==1500?3:6);tap(&u,x,y);
            assert(u.view==FREQ_CONFIRM && u.boost.mhz==mhz);
            tap(&u,21,back);assert(u.view==FREQ_PICK && u.boost.mhz==mhz && pref==mhz);
            tap(&u,x,y);assert(u.view==FREQ_CONFIRM);u.confirm_after=1;assert(confirm_tick(&u));
            tap(&u,x,y);assert(u.boost.mhz==(mhz==1500?1350:1500) && u.view==HOME);
            tap(&u,open,y);select_rate(&u,0);
            if(mhz==1600){
                assert(u.edit_mv==1000);
                tap(&u,volt_left(&u)+10,y);select_volt(&u,900);tap(&u,x,y);
            }
            tap(&u,x,y);assert(u.boost.mhz==1100 && u.choice==1100 && u.view==HOME);
            tap(&u,sw,y);assert(u.boost.mode==M_OFF);
        }
        tap(&u,open,y);select_rate(&u,7);tap(&u,x,y);tap(&u,sw,y);
        assert(u.view==FREQ_CONFIRM);
        u.boost.mode=M_SCAN;u.confirm_after=1;assert(confirm_tick(&u));
        int n=requests;tap(&u,x,y);
        assert(u.view==HOME && requests==n && u.boost.mode==M_SCAN);
        tap(&u,r.dynamic+12,y);
        tap(&u,sw,y);assert(u.view==FREQ_CONFIRM);
        u.text.data.state=JOB_WORK;u.confirm_after=1;assert(confirm_tick(&u));
        tap(&u,x,y);assert(u.view==HOME && u.boost.mode==M_OFF && u.notice==6);
    }
    pref=DEFAULT_MHZ;
    puts("OK: 9 rates x 10 layouts, no writes on selection, save, cancel, app hide, double tap, explicit re-confirm, live switch, stale mode and text interlock");
}
static void voltage_checks(void){
    int spans[][2]={{8,552},{180,552},{244,552},{8,380},{8,316}};
    int accepted=0,warnings=0;
    for(int up=0;up<2;up++)for(int j=0;j<5;j++)for(int i=0;i<RATE_COUNT;i++)for(int k=0;k<MV_COUNT;k++){
        int mv=900+10*k,mhz=full_rates[i].mhz;
        Screen u={.top=up,.left=spans[j][0],.right=spans[j][1],.selection=ALL,.choice=1200,.choice_mv=900};
        HomeRow r=home_row(&u);int y=up?26:141,open=r.choose+r.choose_w/2,sw=r.full+12;
        int vx=volt_left(&u)+10,x=u.right-25,vy=VOLT_Y+23+55*up;
        int n=requests;
        boost_refresh(&u.boost);
        tap(&u,open,y);select_rate(&u,i);
        tap(&u,vx,y);assert(u.view==VOLT_PICK && u.draft_mv==900);
        assert(restart_warning(mhz,mv)==((mhz==1600 && mv<=950) || (mhz==1400 && mv==900)));
        accepted++;
        select_volt(&u,mv);assert(u.draft_mv==mv && u.edit_mv==900);
        tap(&u,VOLT_X+VOLT_W,vy);assert(u.draft_mv==mv);
        tap(&u,u.left+15,y);assert(u.view==FREQ_PICK && u.edit_mv==900);
        tap(&u,vx,y);select_volt(&u,mv);tap(&u,x,y);
        assert(u.view==FREQ_PICK && u.edit_mv==mv && u.edit==mhz && u.choice_mv==900);
        if(mhz==1600 && mv<=950){
            select_rate(&u,6);select_rate(&u,i);
            assert(u.edit==1600 && u.edit_mv==mv && strstr(pair_hint(&u,0),"曾重启"));
            assert((strstr(pair_hint(&u,0),"0.950 V")!=NULL)==(mv<950));
            warnings++;
        }
        tap(&u,x,y);assert(u.view==HOME && u.choice_mv==mv && u.choice==mhz);
        assert(requests==n && u.boost.mhz==1000 && u.boost.mv==900);
        tap(&u,sw,y);
        if(needs_confirm(mhz,mv)){
            assert(u.view==FREQ_CONFIRM && u.confirm_after && u.confirm_target==confirm_pair(mhz,mv));
            tap(&u,x,y);assert(requests==n);
            tap(&u,u.left+10,y);assert(u.view==HOME && !u.confirm_target && requests==n);
            tap(&u,sw,y);u.confirm_after=1;assert(confirm_tick(&u));u.edit_mv=mv==900?910:900;
            tap(&u,x,y);assert(u.view==HOME && requests==n && u.notice==9);
            tap(&u,sw,y);u.confirm_after=1;assert(confirm_tick(&u));tap(&u,x,y);
        }
        assert(requests==n+1 && u.boost.mhz==mhz && u.boost.mv==mv);
        stop(&u);assert(u.boost.mhz==mhz && u.boost.mv==mv && !u.confirm_target);
        // Voltage-only handoff at the same MHz, including an interrupted confirmation.
        int next=mv==1000?960:1000;
        tap(&u,open,y);tap(&u,vx,y);select_volt(&u,next);
        tap(&u,x,y);tap(&u,x,y);
        assert(u.view==FREQ_CONFIRM && u.prev_mv==mv && u.prev_mhz==mhz && u.edit_mv==next);
        tap(&u,u.left+10,y);assert(u.view==FREQ_PICK && u.boost.mv==mv);
        tap(&u,x,y);u.confirm_after=1;assert(confirm_tick(&u));tap(&u,x,y);
        assert(u.view==HOME && u.boost.mv==next && u.boost.mhz==mhz && requests==n+2);
        tap(&u,r.dynamic+5,y);assert(u.boost.mode==M_SCAN && u.boost.mv==DEFAULT_MV);
        tap(&u,sw,y);assert(u.view==FREQ_CONFIRM && u.edit_mv==next);
        stop(&u);assert(u.boost.mode==M_SCAN && u.view==HOME && !u.confirm_target);
        tap(&u,r.dynamic+5,y);assert(u.boost.mode==M_OFF);
        tap(&u,open,y);tap(&u,216,up?72:17);tap(&u,x,y);
        assert(u.choice==1200 && u.choice_mv==900 && u.boost.mode==M_OFF && requests==n+4);
    }
    assert(accepted==990 && warnings==60);
    puts("OK: 99 pairs x 10 layouts, all 990 selectable, 60 warning-only cases at 1600 MHz, draft/cancel, voltage-only handoff, stale confirmation, hide, defaults and stock scan");
}
void clock_checks(void);

static void live_temperature_checks(void){
    Screen u={.view=HOME,.left=8,.right=552,.selection=ALL,.choice=1600,.choice_mv=1000};
    int n=requests;
    boost_refresh(&u.boost);
    assert(!confirm_temperatures(&u,38851,3200));
    tap(&u,55,141);
    assert(u.view==FREQ_CONFIRM && u.live_soc==-1 && u.live_battery==-1);
    int pair=u.confirm_target;
    uint64_t delay=u.confirm_after;
    assert(pair==confirm_pair(1600,1000) && delay);
    assert(confirm_temperatures(&u,38851,3200) && u.live_soc==388 && u.live_battery==320);
    assert(!confirm_temperatures(&u,38899,3209));
    assert(confirm_temperatures(&u,38899,3210) && u.live_soc==388 && u.live_battery==321);
    assert(confirm_temperatures(&u,38900,3210) && u.live_soc==389 && u.live_battery==321);
    assert(confirm_temperatures(&u,74999,4499) && u.live_soc==749 && u.live_battery==449);
    assert(confirm_temperatures(&u,75000,4500) && u.live_soc==750 && u.live_battery==450);
    assert(confirm_temperatures(&u,-1,3200) && u.live_soc==-1 && u.live_battery==320);
    assert(confirm_temperatures(&u,40250,-1) && u.live_soc==402 && u.live_battery==-1);
    assert(confirm_temperatures(&u,INT32_MAX,INT32_MIN) && u.live_soc==-1 && u.live_battery==-1);
    assert(confirm_temperatures(&u,0,0) && u.live_soc==0 && u.live_battery==0);
    assert(u.confirm_target==pair && u.confirm_after==delay && n==requests);
    tap(&u,110,141);
    assert(u.view==HOME && !u.confirm_target && !confirm_temperatures(&u,50000,4500));
    tap(&u,55,141);
    assert(u.view==FREQ_CONFIRM && u.live_soc==-1 && u.live_battery==-1);
    stop(&u);assert(u.view==HOME && n==requests && !u.confirm_target);
    puts("OK: live sensor scales, precision, CPU and battery refresh, both thresholds, read failures and fresh entry, no requests");
}
extern void stress_kernel_checks(void);
extern int stress_fail_alloc,stress_flip_fp;
static void stress_ui_checks(void){
    int requests_at_entry=requests;
    const int ranges[][2]={{8,552},{180,552},{244,552},{8,316},{8,380}};
    temp=420;fake_battery=3100;
    for(int j=0;j<5;j++)for(int top=0;top<=1;top++){
        Screen ui={.selection=ALL,.top=top,.left=ranges[j][0],.right=ranges[j][1]};
        Stress *p=&ui.stress;
        int y=18+55*top,cy=68+55*top;
        tap(&ui,480,y);assert(ui.view==STRESS && p->state==READY && p->mode==ST_MIXED);
        tap(&ui,283,cy);assert(p->mode==ST_CLASSIC);
        tap(&ui,280,cy);assert(p->mode==ST_CLASSIC);
        tap(&ui,276,cy);assert(p->mode==ST_MIXED);
        tap(&ui,385,y);assert(p->state==ACTIVE && p->load.src && p->load.dst);
        tap(&ui,410,cy);assert(p->mode==ST_MIXED && p->state==ACTIVE);
        tap(&ui,385,y);assert(p->state==PAUSED && !p->load.src && !p->load.dst && !ui.watch.ref);
        tap(&ui,500,y);assert(p->state==DONE);
        tap(&ui,500,y);assert(p->state==READY);
        tap(&ui,415,cy);tap(&ui,385,y);
        assert(p->state==ACTIVE && p->mode==ST_CLASSIC && !p->load.src && ui.job.id==SIMD_FP);
        tap(&ui,23,y);assert(ui.view==HOME && !ui.watch.ref && !p->load.dst);
    }
    Screen u={.view=STRESS,.selection=ALL,.left=8,.right=552};
    Stress *p=&u.stress;
    raw_soc=74999;fake_battery=4499;
    tap(&u,380,17);
    assert(p->state==ACTIVE && p->temp==749 && p->battery==449);
    raw_soc=75000;step(&u);
    assert(p->state==PAUSED && p->reason==ST_SOC && !p->load.src && !u.watch.ref);
    raw_soc=-1;fake_battery=4500;
    tap(&u,380,17);assert(p->state==PAUSED && p->reason==ST_BATTERY && !p->elapsed);
    fake_battery=-1;tap(&u,380,17);assert(p->reason==ST_NO_TEMP);
    fake_battery=3000;fake_power=4;tap(&u,380,17);assert(p->reason==ST_DARK);
    fake_power=0;fake_bl=0;tap(&u,380,17);assert(p->reason==ST_DARK);
    fake_bl=51;stress_fail_alloc=2;tap(&u,380,17);
    assert(p->reason==ST_ALLOC && !p->load.src && !u.watch.ref);
    tap(&u,380,17);assert(p->state==ACTIVE && p->initial==420);
    p->load.src[ST_WORDS-1]^=1;
    step(&u);assert(p->state==DONE && p->reason==ST_DATA && !p->rounds && !p->load.src && !u.watch.ref);
    tap(&u,380,17);stress_flip_fp=47;step(&u);stress_flip_fp=-1;
    assert(p->state==DONE && p->reason==ST_FLOAT && !p->memory.work && !p->fp.work && !p->load.src && !u.watch.ref);
    tap(&u,380,17);assert(p->state==ACTIVE && !p->reason && !p->elapsed);
    step(&u);temp=447;tap(&u,380,17);
    assert(p->state==PAUSED && p->elapsed>=135000000ull && p->blocks==1 && p->rounds>0);
    assert(p->initial==420 && p->peak==447 && p->temp==447 && !p->load.src && !u.watch.ref);
    uint64_t before=p->elapsed,n=p->rounds;
    step(&u);assert(p->elapsed==before && p->rounds==n);
    tap(&u,380,17);
    for(int k=0;k<3;k++)step(&u);
    assert(p->points==1 && p->memory.rate==p->memory.high && p->memory.rate>0 && !p->blocks);
    assert(p->fp.rate==p->fp.high && p->fp.rate>0 && p->memory.elapsed+p->fp.elapsed<=p->elapsed);
    assert(p->elapsed>before && p->rounds>n && fabs(p->memory.work-p->rounds*(ST_BYTES/1e9))<1e-8);
    assert(fabs(p->fp.work-p->rounds*(ST_FP_OPS/1e9))<1e-8);
    assert(fabs(p->fp.rate-p->rounds*(double)ST_FP_OPS/p->fp.elapsed)<1e-8);
    printf("OK: measured %llu rounds mem=%llu ns (%.4f GB/s) fp=%llu ns (%.4f GFLOPS) total=%llu ns\n",
           (unsigned long long)p->rounds,(unsigned long long)p->memory.elapsed,p->memory.rate,
           (unsigned long long)p->fp.elapsed,p->fp.rate,(unsigned long long)p->elapsed);
    n=p->rounds;
    tap(&u,280,87);assert(!p->focus);
    tap(&u,283,40);assert(p->focus==FLOAT_CHART && p->state==ACTIVE);
    step(&u);assert(p->rounds>n && p->memory.window && p->fp.window && p->focus==FLOAT_CHART);
    tap(&u,400,78);assert(!p->focus);
    tap(&u,276,112);assert(p->focus==MEMORY_CHART);
    temp=430;fake_battery=4500;step(&u);
    assert(p->state==PAUSED && p->reason==ST_BATTERY && p->peak==447 && !p->load.src);
    fake_battery=3100;tap(&u,380,17);stop(&u);
    assert(p->state==PAUSED && p->reason==ST_HIDE && !p->load.src && !u.watch.ref);
    tap(&u,500,17);assert(p->state==DONE && p->rounds && !p->load.src);
    tap(&u,500,17);assert(p->state==READY && !p->rounds && !p->elapsed && !p->memory.work && !p->fp.work && !p->focus);
    tap(&u,410,75);tap(&u,370,17);step(&u);tap(&u,500,17);
    assert(p->state==DONE && p->mode==ST_CLASSIC && p->fp.work>0 && !p->memory.work && !p->rounds && !u.watch.ref);
    tap(&u,400,78);assert(!p->focus);
    tap(&u,22,17);assert(u.view==HOME && requests==requests_at_entry);
    *p=(Stress){.mode=ST_MIXED};
    for(int i=0;i<63;i++){
        meter_add(&p->memory,1,1000000000);
        meter_add(&p->fp,1,1000000000/(i%2?4:2));
        stress_point(p);
    }
    assert(p->points==60 && p->memory.high==1 && p->fp.high==4);
    for(int i=0;i<60;i++)assert(p->memory.history[i]==1 && p->fp.history[i]==(i%2?2:4));
    meter_add(&p->memory,1,500000000);meter_add(&p->fp,1,500000000);stress_point(p);
    assert(p->memory.rate==2 && p->memory.high==2 && p->fp.rate==2 && p->fp.high==4);
    for(int side=0;side<2;side++)for(int st=ACTIVE;st<=DONE;st++){
        u.view=STRESS;u.top=side;p->state=st;
        tap(&u,17,60+55*side);assert(p->focus==MEMORY_CHART);
        tap(&u,80,60+55*side);assert(!p->focus);
        tap(&u,444,60+55*side);assert(p->focus==FLOAT_CHART);
        tap(&u,444,60+55*side);assert(!p->focus && p->state==st);
    }
    puts("OK: independent memory and FP32 time windows, 60 paired points, one phase slowed independently, chart zoom in three states");
    temp=420;
    puts("OK: mixed and classic, ten layouts, two thermal limits, sensor, dark, pause, hide, restart, failure latching, stats, no boost request");
}
void state_checks(void){
    clock_checks();
    stress_kernel_checks();
    stress_ui_checks();
    live_temperature_checks();
    grid_checks();
    stock_checks();
    voltage_checks();
    scan_checks();
    rate_checks();
    Report r={.mask=ALL,.signature=MAGIC};
    for(int i=0;i<COUNT;i++){
        for(int j=0;j<N;j++) r.item[i].sample[j]=ref[i];
    }
    assert(valid(&r) && index_of(&r,ALL)==1000 && index_of(&r,3)==1000);
    assert(ratio(CHASE,70,140)==2);
    r.item[0].sample[0]=NAN;
    assert(!valid(&r));
    Result a={{3,5,1,4,2},0,0};
    summarize(&a,CHASE); assert(a.median==3 && a.best==1);
    summarize(&a,COPY); assert(a.median==3 && a.best==5);
    Screen ui={.selection=ALL,.left=8,.right=552};
    tap(&ui,70,141);assert(ui.boost.mhz==1200);
    tap(&ui,70,141);assert(ui.boost.mhz==1000);
    tap(&ui,180,18);assert(!ui.selection);
    tap(&ui,460,142);assert(ui.view==HOME);
    tap(&ui,40,55);tap(&ui,250,97);
    assert(ui.selection==9);
    tap(&ui,460,142);assert(ui.view==RUN && ui.run.mask==9);
    tap(&ui,500,18);assert(ui.view==HOME && !ui.last.mask);
    ui.top=1;
    tap(&ui,480,73);assert(ui.view==STRESS);
    tap(&ui,390,73);assert(ui.stress.state==ACTIVE);
    stop(&ui);assert(ui.stress.state==PAUSED && ui.stress.reason==4);
    tap(&ui,390,73);assert(ui.stress.state==ACTIVE);
    temp=750;
    step(&ui);
    assert(ui.stress.state==PAUSED && ui.stress.reason==2 && !ui.stress.elapsed);
    temp=-1;
    tap(&ui,390,73);
    assert(ui.stress.state==PAUSED && ui.stress.reason==1);
    tap(&ui,500,73);assert(ui.stress.state==DONE);
    tap(&ui,22,73);assert(ui.view==HOME);
    puts("OK: index, median, latency, selections, cancel, pause on hide, simulated heat and missing sensor");
}
