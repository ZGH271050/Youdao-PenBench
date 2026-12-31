#include "screen.h"
#include "thermal.h"
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>

#ifndef SAVE_PATH
#define SAVE_PATH "/userdata/penbench-8001797697600226-v1.bin"
#endif
#define MAGIC 0x31425053u
#define LIME 0xd3f979
#define INK 0x132211
#define PALE 0xacc0d5
#define SURFACE 0x172333
static const char *title[]={"整数加法","浮点乘加","内存复制","随机延迟","透明混合","图像缩放"};
static const char *type[]={"CPU","CPU","内存","内存","软绘","软绘"};
static const char *unit[]={"GOPS","GFLOPS","MB/s","ns","MPix/s","MPix/s"};
static const char *spec[]={"4 路独立 INT32 加法","NEON 4 路 FP32 乘加","4 MiB 连续复制","4 MiB 随机指针追逐","560×170 逐像素混合","320×180 双线性放大至 560×170"};
static const uint32_t color[]={0x87baff,0x87baff,0x55e4c5,0x55e4c5,0xffba80,0xffba80};
static const double ref[]={1.9021,7.8054,1034.3990,163.0604,103.6474,21.3947};
static int count(int mask){return __builtin_popcount((unsigned)mask);}
static int first(int mask){return __builtin_ctz((unsigned)mask);}
static int next(int mask,int i){
    int tail=mask & ~((2<<i)-1);
    return tail?first(tail):-1;
}
static double ratio(int i,double measurement,double base){
    return i==CHASE?base/measurement:measurement/base;
}
static int index_of(const Report *r,unsigned mask){
    double logsum=0;
    for(int i=0;i<COUNT;i++) if(mask&(1<<i))
        logsum+=log(ratio(i,r->item[i].median,ref[i]));
    return (int)(1000*exp(logsum/count(mask))+.5);
}
static int save_report(const Report *r){
    int fd=open(SAVE_PATH ".tmp",O_CREAT|O_WRONLY|O_TRUNC|O_NOFOLLOW,0600);
    if(fd<0) return 0;
    int ok=write(fd,r,sizeof *r)==sizeof *r;
    if(close(fd)!=0) ok=0;
    if(ok && !rename(SAVE_PATH ".tmp",SAVE_PATH)) return 1;
    unlink(SAVE_PATH ".tmp");return 0;
}
static int valid(Report *r){
    if(r->signature!=MAGIC || !r->mask || r->mask>ALL) return 0;
    for(int i=0;i<COUNT;i++){
        if(!(r->before[i]>=0 && r->before[i]<1e6)) return 0;
        if(!(r->mask&(1<<i))) continue;
        for(int j=0;j<N;j++){
            double v=r->item[i].sample[j];
            if(!(v>0.00001 && v<1e6 && ratio(i,v,ref[i])<100)) return 0;
        }
        summarize(&r->item[i],i);
    }
    return 1;
}
// Leave the occupied corner free. Only inspect the existing PenPulse state.
static void layout(Screen *u){
    u->top=0; u->left=8; u->right=552;
    int fd=open("/tmp/penpulse-8001797697600126/control",O_RDONLY|O_NOFOLLOW);
    if(fd<0) return;
    uint32_t h[4]={0},pos=0;
    int ok=read(fd,h,sizeof h)==sizeof h;
    if(pread(fd,&pos,sizeof pos,24+64*20)!=sizeof pos) pos=0;
    close(fd);
    struct timespec ts;
    clock_gettime(CLOCK_BOOTTIME,&ts);
    uint32_t ms=(uint32_t)ts.tv_sec*1000u+ts.tv_nsec/1000000;
    if(!ok || h[0]!=0x50500102 || !(h[1]&1) || ms-h[3]>3000) return;
    int w=(h[1]&2)?232:168;
    int x=pos?(int)((pos-1)&65535):(h[1]&8?W-w-4:4);
    int y=pos?(int)((pos-1)>>16):(h[1]&16?H-54:4);
    if(x>W-w) x=W-w;
    u->top=y<62;
    if(x+w/2<W/2) u->left=x+w+8; else u->right=x-8;
}
static int stress_sensors(Stress *p){
    int soc=read_thermal(PB_SOC_TEMP),bat=read_thermal(PB_BAT_TEMP);
    p->temp=display_tenths(soc,100);
    p->battery=display_tenths(bat,10);
    if(p->temp>p->peak)p->peak=p->temp;
    if(p->temp<0 || p->battery<0)return ST_NO_TEMP;
    if(soc>=OC_SOC_C*1000)return ST_SOC;
    if(bat>=OC_BAT_C*100)return ST_BATTERY;
    if(read_thermal("/sys/class/backlight/backlight/actual_brightness")<=0 ||
       read_thermal("/sys/class/backlight/backlight/bl_power")!=0)return ST_DARK;
    return ST_OK;
}
static void stress_halt(Screen *u,int state,int reason){
    pen_close(&u->watch);
    stress_release(&u->stress.load);
    finish(&u->job);
    u->stress.state=state;
    u->stress.reason=reason;
}
static void stress_select(Screen *u,int mode){
    stress_halt(u,READY,ST_OK);
    u->stress=(Stress){.mode=mode,.initial=-1,.peak=-1};
    stress_sensors(&u->stress);
    u->view=STRESS;
}
static void stress_start(Screen *u){
    Stress *p=&u->stress;
    if(p->state==DONE)stress_select(u,p->mode);
    int reason=stress_sensors(p);
    if(!reason && pen_start(&u->watch))reason=ST_PEN;
    if(!reason && !(p->mode==ST_MIXED?stress_prepare(&p->load):prepare(&u->job,SIMD_FP)))reason=ST_ALLOC;
    if(reason){stress_halt(u,PAUSED,reason);return;}
    if(!p->elapsed)p->initial=p->peak=p->temp;
    p->reason=ST_OK;
    p->state=ACTIVE;
}
static void meter_add(StressMeter *m,double work,uint64_t elapsed){
    m->work+=work;m->acc+=work;
    m->elapsed+=elapsed;m->window+=elapsed;
}
static void meter_point(StressMeter *m,int n){
    m->rate=m->window?m->acc*1e9/m->window:0;
    m->acc=0;m->window=0;
    if(m->rate>m->high)m->high=m->rate;
    if(n==60){
        memmove(m->history,m->history+1,59*sizeof(double));
        n--;
    }
    m->history[n]=m->rate;
}
static void stress_point(Stress *p){
    // Both graphs cover exactly the same four slices. Their denominators
    // are the sums of their own phase times, never a fixed fraction of wall time.
    if(p->mode==ST_MIXED)meter_point(&p->memory,p->points);
    meter_point(&p->fp,p->points);
    if(p->points<60)p->points++;
    p->blocks=0;
}
static void load_slice(Screen *u){
    Stress *p=&u->stress;
    if(p->state!=ACTIVE)return;
    int reason=stress_sensors(p);
    if(reason){stress_halt(u,PAUSED,reason);return;}
    uint64_t start=now_ns(),end=start;
    uint64_t memory_ns=0,fp_ns=0,first_round=p->rounds;
    double classic_work=0;
    do{
        if(pen_hit(&u->watch,0)){reason=ST_PEN;break;}
        if(p->mode==ST_MIXED){
            reason=stress_round(&p->load,(unsigned)p->rounds);
            if(reason)break;
            p->rounds++;
            memory_ns+=p->load.memory_ns;
            fp_ns+=p->load.fp_ns;
        }else{
            uint64_t a=now_ns();
            double rate=measure(&u->job,27);
            classic_work+=rate*((now_ns()-a)/1e9);
        }
        end=now_ns();
    }while(end-start<135000000ull);
    if(end>start){
        p->elapsed+=end-start;
        if(p->mode==ST_MIXED){
            double completed=(double)(p->rounds-first_round);
            meter_add(&p->memory,completed*ST_BYTES/1e9,memory_ns);
            meter_add(&p->fp,completed*ST_FP_OPS/1e9,fp_ns);
        }else meter_add(&p->fp,classic_work,end-start);
        if(++p->blocks==4)stress_point(p);
    }
    if(!reason && !p->blocks)reason=stress_sensors(p);
    if(reason)stress_halt(u,reason==ST_DATA || reason==ST_FLOAT?DONE:PAUSED,reason);
}
void stop(Screen *u){
    u->confirm_after=0;u->confirm_target=0;u->edit=u->edit_mv=u->draft_mv=0;
    if(u->view==STRESS && u->stress.state==ACTIVE)stress_halt(u,PAUSED,ST_HIDE);
    else{pen_close(&u->watch);finish(&u->job);stress_release(&u->stress.load);}
    if(u->view==TEXT_TEST)text_stop(&u->text);
    if(u->view==STRESS && u->stress.state==PAUSED) return;
    u->view=HOME;
}
void open_screen(Screen *u){
    stop(u);
    layout(u);
    u->choice=boost_preference(&u->choice_mv);
    boost_refresh(&u->boost);
    u->selection=ALL;
    u->notice=0;
    int fd=open(SAVE_PATH,O_RDONLY|O_NOFOLLOW);
    if(fd>=0){
        Report r={0};
        if(read(fd,&r,sizeof r)==sizeof r && valid(&r)) u->last=r;
        close(fd);
    }
}
static void begin(Screen *u,int mask){
    if(!mask) return;
    boost_refresh(&u->boost);
    text_refresh(&u->text);
    if(u->text.data.state==JOB_WORK){u->notice=6;return;}
    if(u->boost.busy) return;
    if(pen_start(&u->watch)){u->notice=7;return;}
    u->run_mhz=u->boost.mhz;
    u->notice=0;
    u->view=RUN;
    u->run=(Report){.mask=mask,.signature=MAGIC,.start_temp=temperature()};
    u->idx=first(mask); u->round=-1; u->start=now_ns();
}
void step(Screen *u){
    if(u->view==STRESS){
        if(u->stress.state==READY)stress_sensors(&u->stress);
        else load_slice(u);
        return;
    }
    if(u->view!=RUN) return;
    if(pen_hit(&u->watch,0)){stop(u);u->notice=7;return;}
    int t=temperature();
    if(t>=800 || now_ns()-u->start>15000000000ull){
        stop(u);u->notice=t>=800?1:2;return;
    }
    int i=u->idx;
    if(u->round<0){
        if(!prepare(&u->job,i)){stop(u);u->notice=3;return;}
        measure(&u->job,14);
        u->round=0;
        return;
    }
    Result *r=&u->run.item[i];
    r->sample[u->round++]=measure(&u->job,60);
    if(u->round<N) return;
    summarize(r,i);
    finish(&u->job);
    u->idx=next(u->run.mask,i);
    u->round=-1;
    if(pen_hit(&u->watch,0)){stop(u);u->notice=7;return;}
    if(u->idx>=0) return;
    pen_close(&u->watch);
    boost_refresh(&u->boost);
    if(u->run_mhz!=u->boost.mhz){stop(u);u->notice=5;return;}
    u->run.ms=(now_ns()-u->start)/1000000;
    u->run.end_temp=temperature();
    for(int j=0;j<COUNT;j++)
        u->run.before[j]=(u->last.mask&(1u<<j))?u->last.item[j].median:u->last.before[j];
    u->last=u->run;
    u->notice=save_report(&u->last)?0:4;
    u->detail=i;
    u->view=count(u->last.mask)==1?DETAIL:REPORT;
}
static int cell(int x,int y){
    if(x<8 || x>=552 || y<39 || y>=115) return -1;
    return ((x-8)/183)*2+(y>=77);
}
// A single geometry for painting and hit testing, including both PenPulse
// sizes, the mirrored overlay position and the vertically rotated layout.
typedef struct {int full,choose,dynamic,tools,test,full_w,choose_w,dyn_w,tool_w,test_w;} HomeRow;
static HomeRow home_row(const Screen *u){
    int span=u->right-u->left, gap=span<400?4:6;
    int choose=span<400?34:44, usable=span-3*gap-choose-2;
    int fw=usable*(span<400?27:23)/100, dw=usable*25/100, tw=usable*23/100;
    int x=u->left, pick=x+fw+2, second=pick+choose+gap, tools=second+dw+gap, test=tools+tw+gap;
    return (HomeRow){x,pick,second,tools,test,fw,choose,dw,tw,u->right-test};
}
static int target_mhz(const Screen *u){
    const Boost *b=&u->boost;
    if(b->mode==M_MANUAL && !b->busy && full_rate(b->mhz))return b->mhz;
    return full_rate(u->choice)?u->choice:DEFAULT_MHZ;
}
static int target_mv(const Screen *u){
    const Boost *b=&u->boost;
    if(b->mode==M_MANUAL && !b->busy && valid_mv(b->mv))return b->mv;
    return valid_mv(u->choice_mv)?u->choice_mv:DEFAULT_MV;
}
static void save_choice(Screen *u,int mhz,int mv){
    if(mhz==u->choice && mv==u->choice_mv)return;
    if(boost_save(mhz,mv)){u->choice=mhz;u->choice_mv=mv;}
    else u->notice=8;
}
static void apply_full(Screen *u,int mhz,int mv,int confirmed){
    if(!confirm_pair(mhz,mv))return;
    text_refresh(&u->text);
    if(u->text.data.state==JOB_WORK){u->view=HOME;u->notice=6;return;}
    if(needs_confirm(mhz,mv) && !confirmed){
        u->from=u->view;
        u->prev_mode=u->boost.mode;
        u->prev_mhz=u->boost.mhz;
        u->prev_mv=u->boost.mv;
        u->edit=mhz;u->edit_mv=mv;
        u->confirm_target=confirm_pair(mhz,mv);
        u->live_soc=u->live_battery=-1;
        u->view=FREQ_CONFIRM;
        u->confirm_after=now_ns()+(mv>DEFAULT_MV || mhz>=1400?1200000000ull:650000000ull);
        return;
    }
    u->view=HOME;
    if(boost_request(&u->boost,M_MANUAL,mhz,mv,confirmed))save_choice(u,mhz,mv);
    else if(!u->boost.reason)u->notice=9;
}
static void mode_tap(Screen *u,int mode){
    text_refresh(&u->text);
    if(u->boost.busy)return;
    // The button is always a stop when this mode is already enabled.
    // A lost worker with a known clock can only be restored.
    if(u->boost.mode==mode || (mode==M_MANUAL && u->boost.orphan)){
        if(!boost_request(&u->boost,M_OFF,STOCK_MHZ,DEFAULT_MV,0) && !u->boost.reason)u->notice=9;
        return;
    }
    if(u->text.data.state==JOB_WORK){u->notice=6;return;}
    if(mode==M_MANUAL)apply_full(u,target_mhz(u),target_mv(u),0);
    else if(!boost_request(&u->boost,M_SCAN,DEFAULT_MHZ,DEFAULT_MV,0) && !u->boost.reason)u->notice=9;
}
// Row 1 starts with a stop shortcut. Row 2 covers 1400..1600 MHz.
enum { CHIP_X=10, CHIP_Y=40, CHIP_DX=109, CHIP_DY=39, CHIP_W=104, CHIP_H=35, COLS=5 };
_Static_assert(RATE_COUNT+1==2*COLS,"frequency tiles");
static int chip_at(int x,int y){
    x-=CHIP_X;y-=CHIP_Y;
    if(x<0 || y<0 || x>=COLS*CHIP_DX || y>=2*CHIP_DY ||
       x%CHIP_DX>=CHIP_W || y%CHIP_DY>=CHIP_H)return -1;
    return x/CHIP_DX+COLS*(y/CHIP_DY);
}
// One full-height stock tile and two rows of five raised setpoints.
enum { VOLT_X=10, VOLT_DX=91, VOLT_W=85, VOLT_Y=CHIP_Y, VOLT_H=CHIP_H };
_Static_assert(MV_COUNT==1+2*COLS,"voltage tiles");
typedef struct {int x,y,w,h;} Tile;
static Tile volt_tile(int i){
    if(!i)return (Tile){VOLT_X,VOLT_Y,VOLT_W,CHIP_DY+VOLT_H};
    return (Tile){VOLT_X+(1+(i-1)%COLS)*VOLT_DX,VOLT_Y+(i-1)/COLS*CHIP_DY,VOLT_W,VOLT_H};
}
static int volt_at(int x,int y){
    for(int i=0;i<MV_COUNT;i++){
        Tile t=volt_tile(i);
        if(x>=t.x && x<t.x+t.w && y>=t.y && y<t.y+t.h)return DEFAULT_MV+i*MV_STEP;
    }
    return 0;
}
static int save_width(const Screen *u){return u->right-u->left<400?88:130;}
static int volt_width(const Screen *u){return u->right-u->left<400?99:148;}
static int volt_left(const Screen *u){return u->right-save_width(u)-6-volt_width(u);}
static int confirm_width(const Screen *u){return (u->right-u->left-10)/2;}
static int cancel_width(const Screen *u){return u->right-u->left<400?66:108;}
static int select_width(const Screen *u){return u->right-u->left<400?119:150;}
static void freq_tap(Screen *u,int x,int y){
    int back=y<39 && x<48;
    int bottom=y>=120 && y<164 && x>=u->left && x<u->right;
    if(u->view==VOLT_PICK){
        if(back || (bottom && x<u->left+cancel_width(u))){u->view=FREQ_PICK;return;}
        int mv=volt_at(x,y);
        if(mv){
            if(confirm_pair(u->edit,mv))u->draft_mv=mv;
            return;
        }
        if(bottom && x>=u->right-select_width(u) && confirm_pair(u->edit,u->draft_mv)){
            u->edit_mv=u->draft_mv;u->view=FREQ_PICK;
        }
        return;
    }
    if(u->view==FREQ_CONFIRM){
        if(back || (bottom && x<u->left+confirm_width(u))){
            u->view=u->from;u->confirm_after=0;u->confirm_target=0;
            return;
        }
        if(!bottom || x<u->right-confirm_width(u) || u->confirm_after)return;
        boost_refresh(&u->boost);
        int pair=u->confirm_target;u->confirm_target=0;
        if(!pair || pair!=confirm_pair(u->edit,u->edit_mv) || u->boost.orphan ||
           u->boost.busy || u->boost.mode!=u->prev_mode || u->boost.mv!=u->prev_mv ||
           (u->prev_mode!=M_SCAN && u->boost.mhz!=u->prev_mhz)){
            u->view=HOME;u->notice=9;return;
        }
        apply_full(u,u->edit,u->edit_mv,pair);
        return;
    }
    if(back){u->view=HOME;return;}
    int index=chip_at(x,y);
    if(index>=0){u->edit=index?full_rates[index-1].mhz:STOCK_MHZ;return;}
    if(x>=187 && x<321 && y>=3 && y<36){u->edit=DEFAULT_MHZ;u->edit_mv=DEFAULT_MV;return;}
    if(!bottom || u->boost.busy)return;
    int save=x>=u->right-save_width(u);
    if(u->edit==STOCK_MHZ){
        // A stop is not a new target. Do not replace the saved pair, raise a
        // voltage or turn on a mode, even if the previous worker just exited.
        if(!save)return;
        int previous=u->boost.mode;
        boost_refresh(&u->boost);
        u->view=HOME;
        if(u->boost.busy || u->boost.orphan || u->boost.mode!=previous)u->notice=9;
        else if(previous!=M_OFF && !boost_request(&u->boost,M_OFF,STOCK_MHZ,DEFAULT_MV,0)
                && !u->boost.reason)u->notice=9;
        return;
    }
    if(x>=volt_left(u) && x<volt_left(u)+volt_width(u)){
        u->draft_mv=u->edit_mv;u->view=VOLT_PICK;return;
    }
    if(!save || !confirm_pair(u->edit,u->edit_mv))return;
    int was_full=u->boost.mode==M_MANUAL;
    int old_mhz=u->boost.mhz,old_mv=u->boost.mv;
    boost_refresh(&u->boost);
    if(u->boost.busy || u->boost.orphan || was_full!=(u->boost.mode==M_MANUAL) ||
       (was_full && (old_mhz!=u->boost.mhz || old_mv!=u->boost.mv))){
        u->view=HOME;u->notice=9;return;
    }
    if(was_full && (u->edit!=u->boost.mhz || u->edit_mv!=u->boost.mv))apply_full(u,u->edit,u->edit_mv,0);
    else{save_choice(u,u->edit,u->edit_mv);u->view=HOME;}
}
// Repaint once when the second button becomes available. Discard a pending
// confirmation when the application is hidden or the user backs out.
int confirm_tick(Screen *u){
    if(u->view!=FREQ_CONFIRM || !u->confirm_after || now_ns()<u->confirm_after)return 0;
    u->confirm_after=0;
    return 1;
}
int confirm_temperatures(Screen *u,int soc_raw,int battery_raw){
    if(u->view!=FREQ_CONFIRM)return 0;
    int soc=display_tenths(soc_raw,100),bat=display_tenths(battery_raw,10);
    int changed=soc!=u->live_soc || bat!=u->live_battery;
    u->live_soc=soc;u->live_battery=bat;
    return changed;
}
int tap(Screen *u,int x,int y){
    if((unsigned)x>=W || (unsigned)y>=H) return 0;
    if(u->top) y=(y+115)%170;
    if(u->view==FREQ_PICK || u->view==VOLT_PICK || u->view==FREQ_CONFIRM){freq_tap(u,x,y);return 0;}
    int i=cell(x,y);
    if(u->view==RUN){
        if(x>=450 && y<50) stop(u);
        return 0;
    }
    if(u->view==STRESS){
        Stress *p=&u->stress;
        if(p->state==READY && y>=40 && y<113){
            if(x>=8 && x<277)p->mode=ST_MIXED;
            if(x>=283 && x<552)p->mode=ST_CLASSIC;
        }else if(p->mode==ST_MIXED && y>=40 && y<113 && x>=8 && x<552){
            if(p->focus)p->focus=BOTH_CHARTS;
            else if(x<277)p->focus=MEMORY_CHART;
            else if(x>=283)p->focus=FLOAT_CHART;
        }
        if(y>=39) return 0;
        if(x<48){
            p->state=DONE;stop(u);
        }else if(x>=450 && p->state==DONE){
            stress_select(u,p->mode);
        }else if(x>=450 && p->state!=READY && p->state!=DONE){
            if(p->state==ACTIVE)stress_sensors(p);
            stress_halt(u,DONE,ST_OK);
        }else if(x>=320 && x<450){
            if(p->state==ACTIVE){
                stress_halt(u,PAUSED,stress_sensors(p));
            }else stress_start(u);
        }
        return 0;
    }
    if(u->view==VIDEO_SETUP){
        if(y<39 && x<48){u->view=TOOLS;video_refresh(&u->video);return 0;}
        if(y>=40 && y<115 && x>=8 && x<552 && (x-8)%183<177){
            int mode=(x-8)/183;
            video_choose(&u->video,mode);
        }
        return 0;
    }
    if(u->view==TEXT_TEST || u->view==TOOLS){
        if(y<39 && x<48){
            if(u->view==TEXT_TEST){text_stop(&u->text);u->view=TOOLS;}
            else u->view=HOME;
            return 0;
        }
        text_refresh(&u->text);
        if(u->view==TEXT_TEST){
            if(y<39 && x>=438){
                if(u->text.data.state==JOB_WORK)text_stop(&u->text);
                else if(!u->boost.busy)text_begin(&u->text,TXT_TRANSLATE);
            }
            return 0;
        }
        if(y<39 && x>=265 && x<393){
            video_refresh(&u->video);u->view=VIDEO_SETUP;return 0;
        }
        if(y>=40 && y<115 && x>=8 && x<552){
            if(x<188){
                if(u->text.data.state!=JOB_WORK)mode_tap(u,M_SCAN);
            }else if(x>=191 && x<369){
                if(u->text.data.state==JOB_WORK && u->text.data.kind==TXT_WARM)text_stop(&u->text);
                else if(!u->boost.busy)text_begin(&u->text,TXT_WARM);
            }else if(x>=374 && !u->boost.busy && u->text.data.state!=JOB_WORK){
                text_begin(&u->text,TXT_TRANSLATE);u->view=TEXT_TEST;
            }
        }
        return 0;
    }
    if(y<39 && x<48){
        if(u->view==HOME) return 1;
        u->view=u->view==DETAIL && count(u->last.mask)>1?REPORT:HOME;
        u->notice=0;return 0;
    }
    if(u->view==HOME){
        u->notice=0;
        if(i>=0) u->selection^=1<<i;
        else if(y>=120 && y<164 && x>=u->left && x<u->right){
            HomeRow r=home_row(u);
            if(x<r.full+r.full_w)mode_tap(u,M_MANUAL);
            else if(x>=r.choose && x<r.choose+r.choose_w && !u->boost.busy){
                boost_refresh(&u->boost);
                if(!u->boost.busy && !u->boost.orphan){u->edit=target_mhz(u);u->edit_mv=target_mv(u);u->view=FREQ_PICK;}
            }
            else if(x>=r.dynamic && x<r.dynamic+r.dyn_w)mode_tap(u,M_SCAN);
            else if(x>=r.test)begin(u,u->selection);
            else if(x>=r.tools && x<r.tools+r.tool_w){
                u->view=TOOLS;boost_refresh(&u->boost);text_refresh(&u->text);video_refresh(&u->video);
            }
        }
        else if(y<39 && x>=144){
            if(x<219) u->selection=u->selection==ALL?0:ALL;
            else if(x<320) begin(u,3);
            else if(x<422){
                if(u->last.mask){u->view=REPORT;
                    if(count(u->last.mask)==1){u->view=DETAIL;u->detail=first(u->last.mask);}}
            }else{
                text_refresh(&u->text);
                if(u->text.data.state==JOB_WORK){u->notice=6;return 0;}
                stress_select(u,ST_MIXED);
            }
        }
    }else if(u->view==REPORT){
        if(i>=0 && (u->last.mask&(1u<<i))){u->view=DETAIL;u->detail=i;}
        if(x>=440 && y<39) begin(u,u->last.mask);
    }else if(u->view==DETAIL){
        if(x>=440 && y<39) begin(u,1<<u->detail);
    }
    return 0;
}
static void back(Surface s){
    line(s,27,11,19,19,3,WHITE);line(s,19,19,27,27,3,WHITE);
}
static void button(Surface s,int x,int y,int w,int h,const char *label,int bright){
    box(s,x,y,w,h,9,bright==1?LIME:bright==2?0x233c58:SURFACE);
    center(s,x+w/2,y+h/2-1,16,bright==1?INK:bright==2?BLUE:bright==3?0x627388:WHITE,label);
}
static void fmt(char *b,double v){
    snprintf(b,32,v>=1000?"%.0f":v>=100?"%.1f":v>=10?"%.2f":"%.3f",v);
}
static const char *why[]={"","设备不匹配","温度保护","测温异常","系统调频","供电变化","切换失败","请恢复或重启","应用已更新","监测中断","未找到笔头","电量异常","频率校验失败","时钟未锁定","时钟源异常"};
_Static_assert(sizeof why / sizeof *why==B_LAST+1,"clock reasons");
static void home_controls(Surface s,Screen *u);
static void home(Surface s,Screen *u){
    char b[64];
    back(s);
    text(s,48,18,18,WHITE,"极速跑分");
    button(s,144,3,72,33,u->selection==ALL?"清空":"全选",0);
    button(s,222,3,94,33,"仅测 CPU",2);
    button(s,322,3,96,33,"上次成绩",u->last.mask?0:3);
    button(s,424,3,127,33,"CPU 压测",2);
    home_controls(s,u);
    Boost *oc=&u->boost;
    HomeRow r=home_row(u);
    for(int i=0;i<COUNT;i++){
        int x=8+i/2*183,y=40+i%2*38,on=u->selection&(1<<i);
        uint32_t c=on?color[i]:MUTED;
        box(s,x,y,177,35,9,on?mix(BG,color[i],39):SURFACE);
        box(s,x+11,y+8,19,19,6,on?c:0x455365);
        if(on){
            line(s,x+15,y+17,x+19,y+21,2.5,BG);line(s,x+19,y+21,x+26,y+13,2.5,BG);
        }else box(s,x+13,y+10,15,15,4,SURFACE);
        text(s,x+39,y+17,16,on?WHITE:PALE,title[i]);
        right(s,x+164,y+17,14,c,i==1?"NEON":type[i]);
    }
    snprintf(b,sizeof b,"开始测试  ·  %d 项",count(u->selection));
    if(r.test_w<126)snprintf(b,sizeof b,"测 %d 项",count(u->selection));
    button(s,r.test,120,r.test_w,44,u->selection?b:(r.test_w>=90?"请先选择":"请勾选"),u->selection && !oc->busy?1:3);
}
// Both choices are visible on the home page. The active mode and the
// observed frequency are separate: a dynamic worker can be at 1000 MHz.
static void clock_card(Surface s,int x,int w,const Boost *b,int mode,int mhz,int mv,const char *note){
    int full=mode==M_MANUAL;
    int orphan=full && b->orphan;
    int on=b->mode==mode || orphan;
    int pending=b->busy && (b->target==mode || (b->target==M_OFF && on));
    uint32_t accent=full?GOLD:MINT;
    int wide=w>=106;
    box(s,x,5,w,44,10,on?(full?0x422e1d:0x123c36):SURFACE);
    const char *name=full?"全程超频":"动态超频";
    char value[48];
    snprintf(value,sizeof value,"%.3f GHz",mhz/1000.);
    if(full && mv>DEFAULT_MV){
        snprintf(value,sizeof value,"%.3fG · %dmV",mhz/1000.,mv);
        if(width(12,value)>w-2)snprintf(value,sizeof value,"%.3f %.2fV",mhz/1000.,mv/1000.);
    }
    const char *desc=full?value:on?(b->mhz==DEFAULT_MHZ?"已开  加速中":"已开  待抬笔"):"抬笔后提频";
    if(pending)desc="切换中";
    else if(!b->mhz && !b->guarded)desc="不可用";
    int mid=x+w/2;
    if(wide){
        int sx=mid-49;
        box(s,sx,11,27,16,8,on?accent:0x495b70);
        dot(s,sx+(on?19:8),18.5f,5.5f,on?INK:WHITE);
        text(s,mid-16,18,16,on?accent:WHITE,name);
    }else{
        int compact=w<72;
        dot(s,mid-(compact?20:31),18,3,on?accent:0x6b8097);
        center(s,mid+4,18,14,on?accent:WHITE,compact?(full?"全程":"动态"):name);
    }
    if(!wide && !full && width(12,desc)>w-2)desc=on?(b->mhz==DEFAULT_MHZ?"加速中":"待抬笔"):"抬笔提频";
    if(note && width(12,note)>w-2)note=b->reason==B_RECOVER?"请重启":"操作失败";
    uint32_t fg=note?BAD:pending?MUTED:full && (mhz>=1400 || mv>DEFAULT_MV)?BAD:on?accent:full && mhz>DEFAULT_MHZ?GOLD:PALE;
    center(s,mid,36,12,fg,note?note:desc);
}
static void home_controls(Surface target,Screen *u){
    int offset=target.h==H?115:0;
    Surface s={target.data+offset*W,W,55};
    HomeRow r=home_row(u);
    const Boost *oc=&u->boost;
    const char *msg[]={"","温度高","超时","内存不足","未能保存","频率变动","任务未完成","扫词优先","选频保存失败","状态已变"};
    const char *note=u->notice?msg[u->notice]:(oc->reason && !oc->busy?why[oc->reason]:NULL);
    clock_card(s,r.full,r.full_w,oc,M_MANUAL,target_mhz(u),target_mv(u),note);
    box(s,r.choose,5,r.choose_w,44,9,0x233c58);
    int cx=r.choose+r.choose_w/2;
    uint32_t ic=oc->busy?MUTED:BLUE;
    for(int n=0;n<2;n++){
        int y=15+7*n;
        line(s,cx-9,y,cx+9,y,1.8f,ic);
        dot(s,cx+(n?-4:4),y,2.8f,ic);
    }
    center(s,cx,36,12,ic,"选频");
    clock_card(s,r.dynamic,r.dyn_w,oc,M_SCAN,DEFAULT_MHZ,DEFAULT_MV,NULL);
    int mid=r.tools+r.tool_w/2,wide=r.tool_w>=90;
    box(s,r.tools,5,r.tool_w,44,10,0x203448);
    center(s,mid-(wide?5:0),18,wide?16:14,BLUE,"加速工具");
    if(wide){
        line(s,mid+33,15,mid+37,19,2,BLUE);
        line(s,mid+37,19,mid+33,23,2,BLUE);
    }
    char v[64];
    if(!oc->mhz)snprintf(v,sizeof v,"%s",oc->guarded?"切换中":wide?"未读到频率":"无法读取");
    else{
        snprintf(v,sizeof v,"%.3f GHz · %d°C",oc->mhz/1000.,oc->degrees);
        if(oc->degrees<0 || width(12,v)>r.tool_w-4)snprintf(v,sizeof v,"%.3f GHz",oc->mhz/1000.);
    }
    center(s,mid,36,12,oc->mhz>STOCK_MHZ?GOLD:PALE,v);
}
static uint32_t rate_color(int mhz){
    return mhz>=1400?BAD:mhz>DEFAULT_MHZ?GOLD:mhz==DEFAULT_MHZ?MINT:BLUE;
}
static void live_column(Surface s,int x,const char *name,int tenths,int limit){
    char str[40];
    if(tenths<0)snprintf(str,sizeof str,"%s 未读到",name);
    else snprintf(str,sizeof str,"%s %d.%d°C",name,tenths/10,tenths%10);
    text(s,x,10,14,tenths<0 || tenths>=limit*10?BAD:WHITE,str);
    snprintf(str,sizeof str,"%s %d°C",name,limit);
    text(s,x,29,14,PALE,str);
}
static void confirmation_header(Surface s,const Screen *u){
    const Boost *b=&u->boost;
    char freq[32],volts[32];
    box(s,162,5,1,29,0,TRACK);
    text(s,172,10,14,MINT,"实时温度");
    text(s,172,29,14,GOLD,"保护上限");
    live_column(s,238,"CPU",u->live_soc,OC_SOC_C);
    live_column(s,327,"电池",u->live_battery,OC_BAT_C);
    box(s,415,5,1,29,0,TRACK);
    if(b->busy)strcpy(freq,"切换中");
    else if(!b->mhz)strcpy(freq,"未读到");
    else snprintf(freq,sizeof freq,"%.3f GHz",b->mhz/1000.);
    if(b->busy)strcpy(volts,"切换中");
    else if(!valid_mv(b->mv))strcpy(volts,"未读到");
    else snprintf(volts,sizeof volts,"%.3f V",b->mv/1000.);
    text(s,423,10,12,MUTED,"当前频率");
    text(s,423,29,12,MUTED,"当前电压");
    right(s,549,10,14,WHITE,freq);
    right(s,549,29,14,b->mv>DEFAULT_MV?GOLD:WHITE,volts);
}
static void frequency_header(Surface s,const Screen *u){
    int confirm=u->view==FREQ_CONFIRM,volt=u->view==VOLT_PICK;
    back(s);
    text(s,46,18,18,WHITE,confirm?"确认全程超频":volt?"DCDC2 电压":"全程选频");
    if(volt){
        char target[48];
        snprintf(target,sizeof target,"目标 %.3f GHz",u->edit/1000.);
        center(s,254,18,16,rate_color(u->edit),target);
    }else if(confirm){
        confirmation_header(s,u);
        return;
    }else{
        text(s,126,19,14,MUTED,"GHz");
        button(s,187,3,134,33,"重置频率电压",2);
    }
    char live[72];
    const Boost *b=&u->boost;
    if(b->busy)strcpy(live,"切换中");
    else if(!b->mhz || !valid_mv(b->mv))strcpy(live,"频率或电压不可用");
    else snprintf(live,sizeof live,"当前 %.3f GHz  ·  %.3f V",b->mhz/1000.,b->mv/1000.);
    right(s,548,18,14,b->mv>DEFAULT_MV?GOLD:PALE,live);
}
// Only the warning changes for these selections. No forced voltage and
// no assumption that every lower setpoint was itself tested.
static int restart_warning(int mhz,int mv){
    return (mhz==1600 && mv<=950) || (mhz==1400 && mv==DEFAULT_MV);
}
static const char *restart_note(int mhz,int mv,int compact){
    if(mhz==1400)return "原压曾重启";
    if(mv==950)return compact?"此组合曾重启":"本机尝试此组合时曾重启";
    return compact?"0.950 V 曾重启":"此频率配 0.950 V 时曾重启";
}
static void voltage_page(Surface s,Screen *u){
    frequency_header(s,u);
    char str[96];
    int valid=confirm_pair(u->edit,u->draft_mv)!=0;
    for(int i=0;i<MV_COUNT;i++){
        Tile t=volt_tile(i);
        int mv=DEFAULT_MV+i*MV_STEP,chosen=mv==u->draft_mv;
        uint32_t c=restart_warning(u->edit,mv) || mv>950?BAD:!i?MINT:GOLD;
        box(s,t.x,t.y,t.w,t.h,9,chosen?c:mix(BG,c,36));
        snprintf(str,sizeof str,"%.3f V",mv/1000.);
        center(s,t.x+t.w/2,t.y+(i?17:24),16,chosen?BG:WHITE,str);
        if(!i)center(s,t.x+t.w/2,t.y+49,14,chosen?BG:c,"原压");
    }
    int cancel=cancel_width(u),pick=select_width(u),compact=u->right-u->left<400;
    int mid=(u->left+cancel+u->right-pick)/2;
    button(s,u->left,120,cancel,44,"取消",2);
    int warn=restart_warning(u->edit,u->draft_mv);
    if(warn)strcpy(str,restart_note(u->edit,u->draft_mv,compact));
    else if(!valid)strcpy(str,"请选择电压");
    else if(u->draft_mv==DEFAULT_MV)strcpy(str,"原压 0.900 V");
    else snprintf(str,sizeof str,compact?"加压 +%d mV":"比原压高 %d mV",u->draft_mv-DEFAULT_MV);
    center(s,mid,130,compact?12:14,!valid || warn?BAD:u->draft_mv>DEFAULT_MV?GOLD:MINT,str);
    center(s,mid,152,compact?12:14,PALE,compact?"加压可能损坏硬件":"供电可能共用，加压可能损坏硬件");
    snprintf(str,sizeof str,"选定 %.3f V",u->draft_mv/1000.);
    button(s,u->right-pick,120,pick,44,valid?str:"请选择电压",valid?1:3);
}
// Short-test notes refer only to the paired sample and this exact setpoint.
static const char *pair_hint(const Screen *u,int compact){
    int hz=u->edit,mv=u->edit_mv;
    if(restart_warning(hz,mv))return restart_note(hz,mv,compact);
    if((hz==1600 && mv==1000) || (hz==1500 && mv==950))
        return compact?"仅测 60 秒":"仅通过一次 60 秒短测";
    if(hz>=1550 || mv>950)return compact?"组合未验证":"这组频率和电压未验证";
    if(mv>DEFAULT_MV)return compact?"加压需确认":"加压需确认，退出应用仍保持";
    if(hz>1400)return "原压未验证";
    return hz>DEFAULT_MHZ?"高档需确认":u->boost.mode==M_MANUAL?"切换先降频":
           u->boost.mode==M_SCAN?"动态仍为原压":"只保存，不开启";
}
static void frequency_page(Surface s,Screen *u){
    frequency_header(s,u);
    char str[80];
    for(int i=0;i<=RATE_COUNT;i++){
        int x=CHIP_X+i%COLS*CHIP_DX,y=CHIP_Y+i/COLS*CHIP_DY;
        int mhz=i?full_rates[i-1].mhz:STOCK_MHZ,chosen=mhz==u->edit;
        uint32_t accent=rate_color(mhz);
        box(s,x,y,CHIP_W,CHIP_H,8,chosen?accent:mix(BG,accent,mhz<=DEFAULT_MHZ?41:33));
        snprintf(str,sizeof str,"%.2f",mhz/1000.);
        text(s,x+12,y+17,18,chosen?BG:WHITE,str);
        if(i)snprintf(str,sizeof str,"+%d%%",(mhz-STOCK_MHZ)/10);
        else strcpy(str,"原频");
        right(s,x+CHIP_W-12,y+17,12,chosen?BG:accent,str);
    }
    int w=save_width(u),x=u->left+4,compact=u->right-u->left<400;
    int full=u->boost.mode==M_MANUAL;
    uint32_t accent=rate_color(u->edit);
    if(u->edit==STOCK_MHZ){
        text(s,x,130,compact?14:16,accent,"1.000 GHz  ·  0.900 V");
        text(s,x,153,compact?12:14,PALE,compact?"保留上次超频目标":"恢复原频原压，保留上次超频目标");
        const char *label=u->boost.busy?"切换中":full?"关闭全程":u->boost.mode==M_SCAN?"关闭动态":"返回首页";
        button(s,u->right-w,120,w,44,label,u->boost.busy?3:1);
        return;
    }
    int raised=u->edit_mv>DEFAULT_MV,confirm=needs_confirm(u->edit,u->edit_mv);
    snprintf(str,sizeof str,compact?"%.3f GHz":"目标 %.3f GHz",u->edit/1000.);
    text(s,x,130,compact?14:16,accent,str);
    text(s,x,153,compact?12:14,raised || u->edit>=1400?BAD:PALE,pair_hint(u,compact));
    int vw=volt_width(u),vx=volt_left(u);
    box(s,vx,120,vw,44,9,raised?0x41292a:0x233c58);
    snprintf(str,sizeof str,"电压 %.3f V",u->edit_mv/1000.);
    center(s,vx+vw/2-(compact?0:6),141,compact?14:16,raised?BAD:BLUE,str);
    if(!compact){
        line(s,vx+vw-18,137,vx+vw-14,141,2,raised?BAD:BLUE);
        line(s,vx+vw-14,141,vx+vw-18,145,2,raised?BAD:BLUE);
    }
    int unchanged=full && u->boost.mhz==u->edit && u->boost.mv==u->edit_mv;
    const char *label=u->boost.busy?"切换中":unchanged?"返回首页":full?
        (confirm?"下一步":"应用设置"):"保存设置";
    button(s,u->right-w,120,w,44,label,u->boost.busy?3:1);
}
static void confirmation_page(Surface s,Screen *u){
    frequency_header(s,u);
    int raised=u->edit_mv>DEFAULT_MV;
    uint32_t color=raised?BAD:rate_color(u->edit);
    box(s,8,40,544,74,11,mix(BG,color,26));
    char value[48];snprintf(value,sizeof value,"%.3f",u->edit/1000.);
    text(s,22,61,26,color,value);text(s,99,63,16,color,"GHz");
    snprintf(value,sizeof value,"%.3f V  +%d mV",u->edit_mv/1000.,u->edit_mv-DEFAULT_MV);
    if(!raised)strcpy(value,"0.900 V  原压");
    center(s,85,94,14,WHITE,value);
    box(s,163,51,2,52,1,mix(BG,color,100));
    int short_only=(u->edit==1600 && u->edit_mv==1000) || (u->edit==1500 && u->edit_mv==950);
    int warn=restart_warning(u->edit,u->edit_mv);
    const char *risk=warn?restart_note(u->edit,u->edit_mv,0):
        raised?"DCDC2 可能共用，加压可能损坏硬件":
        u->edit>1400?"本机未验证此档原压运行":"长期稳定性未知";
    const char *evidence=warn && raised?"DCDC2 可能共用，可能损坏硬件或丢失数据。":
        short_only?"仅通过一次 60 秒短测，可能死机或丢失数据。":
        (u->edit>=1550 || u->edit_mv>950)?"此组合未验证，可能死机或丢失数据。":
        "可能死机或丢失数据，请先保存重要内容。";
    text(s,180,54,16,color,risk);
    text(s,180,78,14,WHITE,evidence);
    text(s,180,100,14,PALE,"退出应用仍保持，关闭或重启后恢复。");
    int w=confirm_width(u),waiting=u->confirm_after!=0;
    button(s,u->left,120,w,44,"取消",2);
    box(s,u->right-w,120,w,44,9,waiting?SURFACE:color);
    const char *label=waiting?"请先阅读提示":warn?(raised?"仍要加压":"仍要开启"):
        raised?"确认加压":u->prev_mode==M_MANUAL?"确认切换":"确认开启";
    center(s,u->right-w/2,141,16,waiting?MUTED:BG,label);
}
void update_home(Surface s,Screen *u){
    int off=u->top?0:115;
    Surface strip={s.data+off*W,W,55};
    HomeRow r=home_row(u);
    box(strip,u->left,3,r.test-u->left-1,49,0,BG);
    home_controls(strip,u);
}
static const char *job_note(int state){
    const char *messages[]={"","处理中","已完成","任务中断","已取消","内存不足","温度或电量保护","频率变动，请重测","译文校验异常","扫词优先，已停止"};
    return messages[(unsigned)state<=JOB_SCAN?state:JOB_FAILED];
}
static void card(Surface s,int x,const char *name,const char *sub,uint32_t tone,int active){
    box(s,x,40,177,74,11,active?0x20394b:SURFACE);
    box(s,x+12,54,5,16,2,tone);
    text(s,x+25,61,18,tone,name);
    text(s,x+12,91,14,PALE,sub);
}
static void tools_page(Surface s,Screen *u){
    TextState *t=&u->text.data;
    Boost *b=&u->boost;
    char v[120],status[120];
    back(s);text(s,48,18,18,WHITE,"加速工具");
    button(s,266,3,126,33,u->video.mode?"视频已加速":"视频加速",u->video.mode?1:2);
    if(b->degrees>=0)snprintf(v,sizeof v,"%d MHz   %d°C",b->mhz,b->degrees);
    else snprintf(v,sizeof v,"%d MHz",b->mhz);
    right(s,546,18,16,b->mhz>STOCK_MHZ?GOLD:BLUE,v);
    int on=b->mode==M_SCAN, fixed=b->mode==M_MANUAL || (!on&&full_rate(b->mhz)),busy=t->state==JOB_WORK;
    if(on)text(s,162,18,14,MINT,b->mhz==DEFAULT_MHZ?"翻译加速中":"等待扫描");
    else if(fixed)text(s,162,18,14,GOLD,"全程超频中");
    card(s,8,b->busy?"切换中":on?"关闭动态超频":"动态超频",on?"抬笔后提频，自动回落":fixed?"切换为抬笔后提频":"抬笔后升至 1.2 GHz",busy?MUTED:on?MINT:BLUE,on);
    card(s,191,busy&&t->kind==TXT_WARM?"取消预读":"模型预读",
        busy&&t->kind==TXT_WARM?(t->n?"中译英  2 / 2":"英译中  1 / 2"):"中英双向  ·  可回收",MINT,busy&&t->kind==TXT_WARM);
    card(s,374,"翻译快测","离线  ·  六条固定句",busy?MUTED:LIME,0);
    if(t->state==JOB_WORK)snprintf(status,sizeof status,"%s",t->kind==TXT_WARM?"后台预读中，可退出应用":"正在翻译");
    else if(b->reason && !b->busy)snprintf(status,sizeof status,"%s",why[b->reason]);
    else if(on && b->scans && b->mhz==DEFAULT_MHZ)snprintf(status,sizeof status,"本次加速中  ·  第 %d 次",b->scans);
    else if(on && b->scans)snprintf(status,sizeof status,"已加速 %d 次  ·  上次 %.1f s",b->scans,b->last_ms*.001);
    else if(on)snprintf(status,sizeof status,"等待抬笔  ·  退出应用后仍有效");
    else if(t->state>=JOB_FAILED)snprintf(status,sizeof status,"上次%s  ·  %s",t->kind==TXT_WARM?"预读":"快测",job_note(t->state));
    else if(t->kind==TXT_WARM && t->state==JOB_DONE)snprintf(status,sizeof status,"上次预读完成  ·  %d ms",t->elapsed);
    else snprintf(status,sizeof status,"超频仅本次开机有效");
    center(s,(u->left+u->right)/2,142,16,MUTED,status);
}
static void video_page(Surface s,Screen *u){
    Video v=u->video;
    back(s);text(s,48,18,18,WHITE,"视频加速");
    right(s,546,18,14,PALE,"仅本次开机  ·  下次播放生效");
    card(s,8,v.mode==0&&!v.error?"原版  ·  当前":"原版","原播放器设置",v.mode==0?LIME:WHITE,v.mode==0);
    card(s,191,v.mode==1?"均衡  ·  当前":"均衡","兼顾画质和速度",v.mode==1?LIME:MINT,v.mode==1);
    card(s,374,v.mode==2?"流畅  ·  当前":"流畅","优先速度，细节减少",v.mode==2?LIME:BLUE,v.mode==2);
    const char *err[]={"","播放器版本不匹配","请先关闭播放器","切换失败，可重启恢复"};
    const char *note=v.error?err[v.error]:v.mode?"已开启  ·  点原版可关闭":"只对视频播放器生效";
    center(s,(u->left+u->right)/2,142,16,v.error?BAD:v.mode?MINT:MUTED,note);
}
static void text_page(Surface s,Screen *u){
    TextState *t=&u->text.data;
    int working=t->state==JOB_WORK;
    char v[128];
    back(s);text(s,48,18,18,WHITE,"翻译快测");
    if(t->rate)snprintf(v,sizeof v,"%d MHz    %d / 6   ·   ms",t->rate,t->n);
    else strcpy(v,"加载中");
    text(s,154,18,16,BLUE,v);
    button(s,440,3,112,33,working?"取消":"重新快测",working?0:1);
    const char *names[]={"英中 5 词","英中 15 词","英中 30 词","英中 60 词","中英短句","中英长句"};
    for(int i=0;i<6;i++){
        int x=8+i/2*183,y=40+i%2*38;
        box(s,x,y,177,35,9,SURFACE);
        text(s,x+10,y+17,14,i<4?BLUE:MINT,names[i]);
        if(i<t->n)snprintf(v,sizeof v,"%d",t->delay[i]);
        else strcpy(v,i==t->n&&working?"...":"--");
        right(s,x+164,y+17,16,i<t->n?WHITE:MUTED,v);
    }
    if(t->state==JOB_DONE)snprintf(v,sizeof v,"加载 %d / %d ms   ·   译文一致",t->loaded[0],t->loaded[1]);
    else if(working)snprintf(v,sizeof v,"本地翻译  ·  不计入综合分");
    else snprintf(v,sizeof v,"%s",job_note(t->state));
    center(s,(u->left+u->right)/2,142,14,t->state>JOB_DONE?BAD:PALE,v);
}
static void progress(Surface s,Screen *u){
    char b[80];
    int i=u->idx,total=count(u->run.mask),done=count(u->run.mask&((1<<i)-1));
    snprintf(b,sizeof b,"正在测试    %d / %d",done+1,total);
    text(s,16,20,16,WHITE,b);
    button(s,454,4,97,34,"取消",0);
    box(s,12,46,536,68,14,SURFACE);
    text(s,30,72,18,color[i],title[i]);
    text(s,127,73,14,PALE,spec[i]);
    if(u->round<0) strcpy(b,"预热中");
    else snprintf(b,sizeof b,"采样 %d / 5",u->round+1);
    right(s,527,72,16,LIME,b);
    int part=done*6+u->round+1;
    box(s,30,94,498,9,4,TRACK);
    if(part) box(s,30,94,498*part/(6*total),9,4,color[i]);
    text(s,u->left,142,14,MUTED,"5 次采样取中位数");
    snprintf(b,sizeof b,"%.1f s",(now_ns()-u->start)/1e9);
    right(s,u->right,142,16,WHITE,b);
}
static void report(Surface s,Screen *u){
    Report *r=&u->last;
    char b[96],v[32];
    back(s);
    if(r->mask==ALL || r->mask==3){
        text(s,47,18,16,WHITE,r->mask==ALL?"综合分":"CPU 分");
        snprintf(b,sizeof b,"%d",index_of(r,r->mask));
        text(s,116,17,26,LIME,b);
    }else text(s,47,18,18,WHITE,"分项成绩");
    snprintf(b,sizeof b,"%d 项   /   %.2f s",count(r->mask),r->ms/1000.);
    text(s,220,18,14,PALE,b);
    button(s,444,3,107,33,"重新测试",1);
    for(int i=0;i<COUNT;i++){
        int x=8+i/2*183,y=40+i%2*38;
        int on=r->mask&(1u<<i);
        box(s,x,y,177,35,8,on?SURFACE:0x101924);
        box(s,x+6,y+8,3,20,1,on?color[i]:TRACK);
        text(s,x+15,y+17,14,on?WHITE:0x607185,title[i]);
        if(on){
            fmt(v,r->item[i].median);
            int w=width(12,unit[i]);
            right(s,x+165-w,y+17,16,color[i],v);
            right(s,x+170,y+18,12,PALE,unit[i]);
        }else right(s,x+165,y+17,14,0x607185,"未测");
    }
    int x=u->left+4,span=u->right-u->left;
    if(u->notice) text(s,x,142,14,BAD,"未能保存");
    else if(r->mask==ALL){
        snprintf(b,sizeof b,"CPU 分  %d",index_of(r,3));
        text(s,x,142,16,LIME,b);
    }else text(s,x,142,14,MUTED,"点击查看详情");
    if(span>=300 && r->end_temp>=0 && r->start_temp>=0){
        snprintf(b,sizeof b,"%.1f°C  -  %.1f°C",r->start_temp/10.,r->end_temp/10.);
        right(s,u->right-4,142,14,PALE,b);
    }
    if(span>460 && r->mask==ALL) center(s,276,142,14,MUTED,"点击查看详情");
}
static void detail(Surface s,Screen *u){
    int i=u->detail;
    Report *r=&u->last;
    Result *v=&r->item[i];
    char b[96],val[32];
    back(s);
    text(s,47,18,18,WHITE,title[i]);
    text(s,144,18,14,PALE,spec[i]);
    button(s,444,3,107,33,"单项重测",1);
    box(s,8,40,174,73,11,SURFACE);
    box(s,188,40,174,73,11,SURFACE);
    box(s,368,40,183,73,11,SURFACE);
    for(int j=0;j<2;j++){
        int x=21+180*j;
        text(s,x,55,14,PALE,j?"最佳值":"中位数");
        right(s,x+148,55,12,MUTED,unit[i]);
        fmt(val,j?v->best:v->median);
        text(s,x,85,34,j?LIME:color[i],val);
    }
    text(s,381,54,14,PALE,"单项分");
    snprintf(b,sizeof b,"%d",index_of(r,1u<<i));
    right(s,538,54,18,WHITE,b);
    if(r->before[i]>0){
        double delta=(ratio(i,v->median,r->before[i])-1)*100;
        snprintf(b,sizeof b,"较上次  %+.1f%%",delta);
        text(s,381,78,14,delta>=0?MINT:GOLD,b);
    }else text(s,381,78,14,MUTED,"首次测试");
    text(s,381,99,12,MUTED,u->notice?"保存失败":i==CHASE?"延迟越低越好":"吞吐量越高越好");
    int x=u->left,span=u->right-u->left;
    if(span>=430){text(s,x,142,14,MUTED,"5 次采样"); x+=80;span-=80;}
    for(int j=0;j<N;j++){
        fmt(val,v->sample[j]);
        center(s,x+(2*j+1)*span/10,span<280?128+(j%2)*23:142,span<320?12:16,v->sample[j]==v->best?LIME:WHITE,val);
    }
}
static void stress_option(Surface s,int x,int active,const char *name,const char *detail){
    box(s,x,40,269,73,10,active?0x193d3c:SURFACE);
    dot(s,x+23,62,9,active?MINT:0x52677b);
    dot(s,x+23,62,active?4:6,active?INK:SURFACE);
    text(s,x+42,62,18,active?MINT:WHITE,name);
    if(active)right(s,x+253,62,14,MINT,"已选");
    text(s,x+15,91,14,active?0xc4e7df:PALE,detail);
}
static void stress_info(Surface s,Screen *u,const char *msg,uint32_t color){
    int span=u->right-u->left;
    int size=width(16,msg)<=span-8?16:width(14,msg)<=span-4?14:12;
    int split=u->stress.mode==ST_MIXED && u->stress.state!=READY;
    center(s,(u->left+u->right)/2,split?153:142,size,color,msg);
}
static double meter_now(const StressMeter *m){
    return m->rate?m->rate:m->window?m->acc*1e9/m->window:0;
}
// Curves share sample indices, not units. Use the visible range and at least
// 20% of its maximum so that tiny measurement noise does not fill the graph.
static void stress_curve(Surface s,const StressMeter *m,int n,int x,int y,int w,int h,uint32_t hue,int large){
    double hi=0,lo=0;
    for(int j=0;j<n;j++){
        double v=m->history[j];
        if(v>hi)hi=v;
        if(!j || v<lo)lo=v;
    }
    lo=fmin(hi*.80,lo*.97);
    hi*=1.04;
    for(int k=0;k<3;k++)box(s,x,y+k*h/2,w+1,1,0,k==2?0x3b5268:0x26384b);
    if(!n || hi<=lo)return;
    if(large){
        char b[32];
        snprintf(b,sizeof b,"%.2f",hi);right(s,x-8,y+2,12,PALE,b);
        snprintf(b,sizeof b,"%.2f",lo);right(s,x-8,y+h-2,12,PALE,b);
    }
    float prevx=0,prevy=0;
    for(int j=0;j<n;j++){
        float px=x+j*(w/59.f),py=y+h*(1-(m->history[j]-lo)/(hi-lo));
        if(j)line(s,prevx,prevy,px,py,large?2.2f:1.8f,hue);
        prevx=px;prevy=py;
    }
    dot(s,prevx,prevy,large?3.2f:2.5f,hue);
}
static void stress_card(Surface s,const StressMeter *m,int n,int x,int w,
                        const char *label,uint32_t hue,int large){
    box(s,x,40,w,73,10,SURFACE);
    text(s,x+12,54,14,SOFT,label);
    double current=meter_now(m);
    char b[64];
    if(current)snprintf(b,sizeof b,"%.2f",current);else strcpy(b,"--");
    text(s,x+11,large?84:77,26,hue,b);
    if(m->elapsed){
        snprintf(b,sizeof b,"平均  %.2f",m->work*1e9/m->elapsed);
        text(s,x+(large?100:12),large?72:101,14,PALE,b);
        snprintf(b,sizeof b,"峰值  %.2f",m->high?m->high:current);
        if(large)text(s,x+100,95,14,PALE,b);
        else right(s,x+w-13,101,14,PALE,b);
    }
    if(large)stress_curve(s,m,n,x+233,51,w-249,50,hue,1);
    else stress_curve(s,m,n,x+110,51,w-125,35,hue,0);
}
static void stress_temps(Surface s,const Screen *u){
    const Stress *p=&u->stress;
    const char *names[]={"芯片","温升","最高","电池"};
    int values[]={p->temp,p->temp-p->initial,p->peak,p->battery};
    uint32_t colors[]={p->reason==ST_SOC?BAD:WHITE,GOLD,SOFT,p->reason==ST_BATTERY?BAD:SOFT};
    int span=u->right-u->left;
    char b[4][48];
    int mixed=p->mode==ST_MIXED;
    int font=16;
    for(int i=0;i<4;i++){
        int valid=i==1?p->temp>=0 && p->initial>=0:values[i]>=0;
        if(valid)snprintf(b[i],sizeof b[i],i==1?"%s %+.1f°C":"%s %.1f°C",names[i],values[i]/10.);
        else snprintf(b[i],sizeof b[i],"%s --",names[i]);
        if(mixed)while(font>12 && width(font,b[i])>span/4-3)font-=2;
    }
    if(mixed){
        for(int i=0;i<4;i++)center(s,u->left+(2*i+1)*span/8,129,font,colors[i],b[i]);
    }else{
        box(s,264,40,287,73,10,SURFACE);
        for(int i=0;i<4;i++){
            int y=i<2?60:92;
            if(i&1)right(s,538,y,font,colors[i],b[i]);
            else text(s,277,y,font,colors[i],b[i]);
        }
    }
}
static void stress_page(Surface s,Screen *u){
    Stress *p=&u->stress;
    int mixed=p->mode==ST_MIXED,failed=p->reason==ST_DATA || p->reason==ST_FLOAT;
    char b[128];
    back(s);
    text(s,45,18,18,WHITE,p->state==READY?"CPU 压测":mixed?"强化混合":"经典浮点");
    const char *state[]={"待开始","运行中","已暂停","已结束"};
    const char *action[]={"开始压测","暂停","继续","重新开始"};
    uint32_t fg=failed?BAD:p->state==ACTIVE?LIME:p->state==READY?MUTED:GOLD;
    dot(s,137,18,3,fg);
    text(s,147,18,14,fg,failed?"出错":state[p->state]);
    unsigned t=(unsigned)(p->elapsed/1000000000);
    snprintf(b,sizeof b,"%02u:%02u:%02u",t/3600,t/60%60,t%60);
    right(s,302,18,16,WHITE,b);
    button(s,321,3,124,33,action[p->state],1);
    button(s,451,3,100,33,p->state==DONE?"选模式":"结束",p->state==READY?3:p->state==DONE?2:0);
    if(p->state==READY){
        stress_option(s,8,mixed,"强化混合","内存校验和浮点运算，双曲线");
        stress_option(s,283,!mixed,"经典浮点","沿用旧版 NEON 浮点负载");
        if(p->temp<0 || p->battery<0)stress_info(s,u,"测温异常，暂不可开始",BAD);
        else{
            int cx=(u->left+u->right)/2;
            snprintf(b,sizeof b,"芯片 %.1f°C    电池 %.1f°C",p->temp/10.,p->battery/10.);
            center(s,cx,130,16,p->temp>=10*OC_SOC_C || p->battery>=10*OC_BAT_C?BAD:WHITE,b);
            snprintf(b,sizeof b,"自动暂停   芯片 %d°C   电池 %d°C",OC_SOC_C,OC_BAT_C);
            center(s,cx,153,14,GOLD,b);
        }
        return;
    }
    if(mixed){
        if(p->focus!=FLOAT_CHART)
            stress_card(s,&p->memory,p->points,8,p->focus?544:269,"校验 GB/s",MINT,p->focus);
        if(p->focus!=MEMORY_CHART)
            stress_card(s,&p->fp,p->points,p->focus?8:283,p->focus?544:269,"浮点 GFLOPS",BLUE,p->focus);
    }else stress_card(s,&p->fp,p->points,8,250,"浮点 GFLOPS",MINT,0);
    stress_temps(s,u);
    static const char *msg[]={"","测温异常，已暂停","芯片达到 75°C，已暂停","熄屏暂停",
        "后台暂停","扫词优先，已暂停","电池达到 45°C，已暂停","内存不足，已暂停",
        "整数或内存校验失败，已停止","浮点校验失败，已停止"};
    _Static_assert(sizeof msg/sizeof *msg==ST_FLOAT+1,"stress reasons");
    if(p->reason)stress_info(s,u,msg[p->reason],failed?BAD:GOLD);
    else if(mixed && p->rounds){
        snprintf(b,sizeof b,"已校验 %.2f GB   ·   0 错误   ·   %s",p->memory.work,p->focus?"点图返回":"点图放大");
        stress_info(s,u,b,MINT);
    }else if(mixed)stress_info(s,u,p->state==ACTIVE?"正在校验":"未完成一轮校验",PALE);
    else stress_info(s,u,"只测浮点吞吐量，不校验结果",PALE);
}
void draw(Surface s,Screen *u){
    box(s,0,0,W,H,0,BG);
    switch(u->view){
    case HOME: home(s,u);break;
    case FREQ_PICK: frequency_page(s,u);break;
    case VOLT_PICK: voltage_page(s,u);break;
    case FREQ_CONFIRM: confirmation_page(s,u);break;
    case RUN: progress(s,u);break;
    case REPORT: report(s,u);break;
    case DETAIL: detail(s,u);break;
    case STRESS: stress_page(s,u);break;
    case TOOLS: tools_page(s,u);break;
    case TEXT_TEST: text_page(s,u);break;
    case VIDEO_SETUP: video_page(s,u);break;
    }
    if(u->top){
        // Rotate 170 rows by 55 using five cycles and a single scanline.
        uint32_t row[W];
        for(int start=0;start<5;start++){
            int i=start;
            memcpy(row,s.data+i*W,sizeof row);
            for(;;){
                int nextrow=(i+115)%H;
                if(nextrow==start)break;
                memcpy(s.data+i*W,s.data+nextrow*W,sizeof row);
                i=nextrow;
            }
            memcpy(s.data+i*W,row,sizeof row);
        }
    }
}
