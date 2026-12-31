// ARM regression checks. Replace the temperature input only in this test binary.
#include "bench.h"
#include "screen.h"
#include <stdio.h>
#undef NDEBUG
#include <assert.h>
static int temp=420;
static int simulated(void){return temp;}
#define temperature simulated
#include "../native/screen.c"
#undef temperature
static int pref=DEFAULT_MHZ,requests;
int boost_preference(void){return pref;}
int boost_save(int mhz){assert(full_rate(mhz));pref=mhz;return 1;}
void boost_refresh(Boost *b){
    if(b->mode!=M_MANUAL)b->mhz=STOCK_MHZ;
    else if(!full_rate(b->mhz))b->mhz=DEFAULT_MHZ;
    b->guarded=b->mode!=M_OFF;
}
int boost_request(Boost *b,int next,int mhz,int confirmed){
    if(next==M_MANUAL)assert(allowed_full(mhz,confirmed));
    else if(next==M_SCAN)assert(mhz==DEFAULT_MHZ && !confirmed);
    else assert(next==M_OFF && mhz==STOCK_MHZ && !confirmed);
    requests++;b->mode=next;b->mhz=mhz;boost_refresh(b);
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
    assert(u->view==FREQ_PICK && i>=0 && i<RATE_COUNT);
    int x=CHIP_X+i%COLS*CHIP_DX+CHIP_W/2,y=CHIP_Y+i/COLS*CHIP_DY+CHIP_H/2;
    tap(u,x,y+(u->top?55:0));assert(u->edit==full_rates[i].mhz);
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
        select_rate(&u,15);
        tap(&u,200,back);assert(u.edit==1200);
        tap(&u,CHIP_X+CHIP_W,CHIP_Y+4+55*up);assert(u.edit==1200);
        select_rate(&u,15);tap(&u,21,back);assert(u.view==HOME && u.choice==1200 && requests==init);
        for(int i=0;i<RATE_COUNT;i++){
            int mhz=full_rates[i].mhz;
            int n=requests;
            tap(&u,open,y);select_rate(&u,i);tap(&u,x,y);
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
            tap(&u,open,y);select_rate(&u,i==15?8:15);tap(&u,x,y);
            assert(u.view==FREQ_CONFIRM && u.boost.mhz==mhz);
            tap(&u,21,back);assert(u.view==FREQ_PICK && u.boost.mhz==mhz && pref==mhz);
            tap(&u,x,y);assert(u.view==FREQ_CONFIRM);u.confirm_after=1;assert(confirm_tick(&u));
            tap(&u,x,y);assert(u.boost.mhz==(i==15?1225:1400) && u.view==HOME);
            tap(&u,open,y);select_rate(&u,0);tap(&u,x,y);
            assert(u.boost.mhz==1025 && u.choice==1025 && u.view==HOME);
            tap(&u,sw,y);assert(u.boost.mode==M_OFF);
        }
        tap(&u,open,y);select_rate(&u,15);tap(&u,x,y);tap(&u,sw,y);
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
    puts("OK: 16 rates x 10 layouts, no writes on selection, save, cancel, app hide, double tap, explicit re-confirm, live switch, stale mode and text interlock");
}
void clock_checks(void);

void state_checks(void){
    clock_checks();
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
