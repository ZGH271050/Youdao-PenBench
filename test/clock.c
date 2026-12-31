#define MOCK_CLOCK
#include "../native/pbclock.c"
#undef NDEBUG
#include <assert.h>

static uint32_t fake[1024];
static int writes,hwerr,bad_rate,thermal,dropped,reads,late,too_fast,wrong_aux;
static int not_idle(int fd){return fd!=15;}
static uint64_t ns(void){static uint64_t n;return n+=late?6000000:60000;}
static int health(void){return thermal;}
static void store_clock(unsigned off,uint32_t value){
    assert(off==SELECT || off==MPLL);
    if(off==MPLL){
        assert(!(fake[SELECT/4]&1));
        assert(value==STOCK || value==goal->csr);
        if(value==goal->csr && hwerr) return;
    }else assert((value&~1u)==0xfffffefe);
    fake[off/4]=value;writes++;
}
static int rate_sample(void){
    reads++;
    if(too_fast)return 1021;
    if(reads<=dropped)return 35;
    if(!(rd(SELECT)&1)) return wrong_aux?697:748;
    return rd(MPLL)==STOCK?998:goal->mhz-2+bad_rate;
}
void clock_checks(void){
    for(int percent=0;percent<=100;percent++)assert(capacity_valid(percent));
    assert(!capacity_valid(-1) && !capacity_valid(101));
    assert(!capacity_valid(INT32_MIN) && !capacity_valid(INT32_MAX));
    puts("OK: full and scan capacity policy accepts 0 through 100, rejects invalid telemetry");
    assert(handoff(0,CMD_DYNAMIC)==M_SCAN && handoff(1,CMD_FULL)==M_MANUAL);
    assert(handoff(0,CMD_FULL)==M_MANUAL && !handoff(1,CMD_DYNAMIC) && !handoff(0,CMD_STOP) && !handoff(1,CMD_STOP));
    assert(!handoff(0,0) && !handoff(1,99));
    assert(protect(43000,3500,0,1,900000)==B_OK);
    assert(protect(60000,3500,0,1,900000)==B_OK);
    assert(protect(74999,3500,0,1,900000)==B_OK);
    assert(protect(75000,3500,0,1,900000)==B_HOT);
    assert(protect(44000,4300,0,1,900000)==B_OK);
    assert(protect(44000,4500,0,1,900000)==B_HOT);
    assert(protect(44000,-1,0,1,900000)==B_SENSOR);
    assert(protect(-1,3300,0,1,900000)==B_SENSOR);
    assert(protect(41000,3200,1,1,900000)==B_COOLING);
    assert(protect(41000,3200,0,0,900000)==B_COOLING);
    assert(protect(41000,3200,0,1,850000)==B_POWER);
    clk=fake;fake[SELECT/4]=0xfffffeff;fake[DIV0/4]=0x10009;
    fake[DIV1/4]=1;fake[FPLL/4]=0x07788101;fake[MPLL/4]=STOCK;
    fake[STATUS/4]=0x70000;
    assert(eligible() && actual()==1000);
    thermal=B_HOT;assert(enable()==B_HOT && !writes);
    thermal=0;
    fake[SELECT/4]^=1u<<14;assert(enable()==B_UNSUPPORTED && !writes);
    fake[SELECT/4]^=1u<<14;
    assert(timed_enable(not_idle,15)==SKIP_BEFORE_WRITE && !writes && eligible());
    too_fast=1;assert(enable()==B_RATE && !writes);too_fast=0;
    reads=0;dropped=8;assert(enable()==B_RATE && !writes && reads==10);
    reads=0;dropped=7;
    assert(!enable() && actual()==1200 && writes==3);
    assert(detail.stage==S_PASSED && detail.base==998 && detail.aux==748 && detail.fast==1198 && reads==16);
    dropped=0;
    assert(!restore() && eligible() && writes==6);
    late=1;assert(enable()==B_PLL && detail.stage==S_PLL && detail.lock_us>=5000);
    late=0;assert(!restore() && eligible());
    hwerr=1;assert(enable()==B_PLL && !restore() && eligible());
    hwerr=0;wrong_aux=1;assert(enable()==B_RATE && detail.stage==S_AUX && !restore() && eligible());
    wrong_aux=0;bad_rate=-300;assert(enable()==B_RATE && detail.stage==S_FAST && !restore() && eligible());
    bad_rate=0;assert(!enable());fake[DIV0/4]=0x20009;
    assert(restore()==B_COOLING && rd(MPLL)==STOCK && rd(DIV0)==0x20009);
    fake[DIV0/4]=0x10009;
    assert(!full_rate(1000) && !full_rate(1525) && !full_rate(1224) && !full_rate(-1));
    for(int v=1025;v<=1650;v+=25)assert(!!full_rate(v)==(v==1100 || v==1200 || (v>=1300 && v<=1600 && !(v%50))));
    assert(!full_mhz(STOCK) && !full_mhz(0x077a8101u));
    assert(!full_action("enable-1400") && !full_action("full-1225") && !full_action("confirmed-1525"));
    assert(!full_action("confirmed-1400x") && !full_action("1200") && !full_action("-1"));
    assert(full_action("enable")->mhz==DEFAULT_MHZ);
    int decoded=0;
    assert(!command_mhz(0x46480000,&decoded) && !command_mhz(-1,&decoded));
    assert(!command_mhz(0x46480ff0,&decoded) && !command_mhz(0x464c00ff,&decoded));
    for(int i=0;i<256;i++){
        int old=0x50470000|(i<<8)|(255^i);
        assert(!command_mhz(old,&decoded) && !handoff(0,old) && !handoff(1,old));
    }
    assert(!valid_mv(890) && !valid_mv(951) && !valid_mv(1010) && !valid_mv(901) && !valid_mv(0));
    assert(valid_mv(960) && valid_mv(1000) && !valid_mv(1001));
    assert(!valid_mv(INT32_MIN) && !valid_mv(INT32_MAX));
    assert(!launch_pair("confirmed-1500-951mV",&decoded) && !launch_pair("confirmed-1500-950mVx",&decoded));
    assert(!launch_pair("confirmed-1500-900mV",&decoded) && !launch_pair("confirmed-1175-910mV",&decoded));
    assert(launch_pair("confirmed-1600",&decoded)==full_rate(1600) && decoded==900);
    assert(launch_pair("confirmed-1600-950mV",&decoded)==full_rate(1600) && decoded==950);
    assert(!launch_pair("confirmed-1600-1010mV",&decoded) && !launch_pair("confirmed-1600-1000mVx",&decoded));
    assert(!launch_pair("confirmed-1000-990mV",&decoded));
    int previous=1000,accepted=0;
    for(int i=0;i<RATE_COUNT;i++){
        goal=full_rates+i;
        int v=goal->mhz;
        assert(v==previous+(previous<1300?100:50) && full_rate(v)==goal);
        assert(goal->action && full_action(goal->action)==goal);
        assert(full_mhz(goal->csr)==v && 25*((goal->csr>>17)&127)==(unsigned)v);
        assert((goal->csr&0xff01ffffu)==0x07008101u);
        for(int mv=900;mv<=1000;mv+=10){
            int token=confirm_pair(v,mv),command=full_command(v,mv,token);
            char arg[ACTION_SIZE];
            accepted++;
            assert(command && command_mhz(command,&decoded)==v && decoded==mv);
            assert(handoff(0,command)==M_MANUAL && handoff(1,command)==M_MANUAL);
            assert((!full_command(v,mv,0))==(v>1200 || mv>900));
            assert(!full_command(v,mv,token+1) && !full_command(v,mv,token-10));
            assert(launch_pair(full_launch(arg,v,mv),&decoded)==goal && decoded==mv);
            if(command!=CMD_FULL)for(int b=0;b<32;b++)assert(!command_mhz((int)((unsigned)command^(1u<<b)),&decoded));
            expected_mv=mv;
            for(int a=900;a<=1000;a+=10)
                assert(protect(74999,4499,0,1,a*1000)==(a==mv?B_OK:B_POWER));
            assert(protect(75000,4400,0,1,mv*1000)==B_HOT);
            assert(protect(74000,4500,0,1,mv*1000)==B_HOT);
            assert(protect(40000,3000,1,1,mv*1000)==B_COOLING);
            assert(protect(40000,3000,0,0,mv*1000)==B_COOLING);
            expected_mv=DEFAULT_MV;
        }
        assert(protect(50000,3200,0,1,900000)==B_OK);
        assert(protect(60000,3200,0,1,900000)==B_OK);
        assert(protect(74999,3200,0,1,900000)==B_OK);
        assert(protect(75000,3200,0,1,900000)==B_HOT);
        assert(protect(75001,3200,0,1,900000)==B_HOT);
        assert(protect(74999,4499,0,1,900000)==B_OK);
        assert(protect(74999,4500,0,1,900000)==B_HOT);
        assert(protect(74000,4501,0,1,900000)==B_HOT);
        assert(protect(74999,3200,0,1,910000)==B_POWER);
        assert(protect(74999,3200,1,1,900000)==B_COOLING);
        assert(protect(-1,3200,0,1,900000)==B_SENSOR);
        assert(protect(40000,3800,0,1,900000)==B_OK);
        assert(protect(40000,4300,0,1,900000)==B_OK);
        goal_mv=1000;
        int before=writes;
        assert(enable()==B_POWER && writes==before);
        expected_mv=goal_mv;
        assert(eligible() && !enable() && actual()==v && detail.fast==v-2);
        assert(rd(MPLL)==goal->csr && !restore() && eligible());
        for(int drift=-25;drift<=25;drift+=50){
            bad_rate=drift;assert(enable()==B_RATE && !restore() && eligible());bad_rate=0;
        }
        fake[MPLL/4]=0x077a8101u;
        int w=writes;
        assert(!actual() && restore()==B_RECOVER && writes==w);
        fake[MPLL/4]=STOCK;
        expected_mv=goal_mv=DEFAULT_MV;
        previous=v;
    }
    assert(previous==1600 && full_rates[DEFAULT_SLOT].mhz==1200);
    assert(accepted==99);
    puts("OK: 99 frequency and voltage pairs, 256 legacy codes, corrupt commands, wrong confirmations, voltage mismatch rejected");
    goal=full_rate(DEFAULT_MHZ);
    puts("OK: 9 rates including scan goal: 74.999/44.99 C allowed, 75.000/75.001 C CPU and 45.00/45.01 C battery stopped independently, voltage and cooling preserved");
    puts("OK: all 9 full rates, command/ack limits, thermal policy, adjacent steps, strict restore and rejected invalid inputs");
    puts("OK: simulated switch, second contact, preemption, clock timeout, bad PLL, wrong estimate, revert, voltage and thermal guards");
}
