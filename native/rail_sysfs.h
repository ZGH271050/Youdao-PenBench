#pragma once
#define PB_VIRTUAL DCDC2_ROOT "reg-virt-consumer.2-dcdc2/"
static int exact_value(const char *path,const char *expected){
    char buf[96]={0};
    int f=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
    if(f<0)return 0;
    ssize_t n=read(f,buf,sizeof buf);
    close(f);
    return n>0 && ((size_t)n==strlen(expected) ||
        ((size_t)n==strlen(expected)+1 && buf[n-1]==0)) && !memcmp(buf,expected,strlen(expected));
}
static int rail_identity(void){
    return exact_value("/proc/device-tree/model","Cvitek Cv1826 for Youdao PineApple V0 version") &&
        exact_value(DCDC2_ROOT "name","axp2101-dcdc2\n") &&
        exact_value(DCDC2_ROOT "state","enabled\n") &&
        access(DCDC2_ROOT "of_node/regulator-always-on",F_OK)==0 &&
        access(DCDC2_ROOT "of_node/regulator-boot-on",F_OK)==0 &&
        exact_value(PB_VIRTUAL "of_node/name","virtual-dcdc2") &&
        number(DCDC2_ROOT "min_microvolts")==500000 && number(DCDC2_ROOT "max_microvolts")==1540000 &&
        number(PB_VIRTUAL "min_microamps")==0 && number(PB_VIRTUAL "max_microamps")==0;
}
static int rail_unused(void){return number(DCDC2_ROOT "num_users")==0;}
static Rail read_rail(void){
    return (Rail){number(PB_VIRTUAL "min_microvolts"),number(PB_VIRTUAL "max_microvolts"),
        number(DCDC2_ROOT "microvolts"),exact_value(DCDC2_ROOT "state","enabled\n")};
}
static int write_rail(int field,int value){
    if((field!=REQ_MIN && field!=REQ_MAX) || !valid_mv(goal_mv) || goal_mv<=DEFAULT_MV ||
       (value!=0 && value!=BASE_UV && value!=goal_mv*1000) ||
       !rail_clock_safe() || !rail_identity())return 0;
    if(value>BASE_UV && (cancel || !eligible() || !battery_readable()))return 0;
    const char *path=field==REQ_MIN?PB_VIRTUAL "min_microvolts":PB_VIRTUAL "max_microvolts";
    char buf[16];
    int n=snprintf(buf,sizeof buf,"%d\n",value);
    if(n<=0 || n>=(int)sizeof buf)return 0;
    int f=open(path,O_WRONLY|O_CLOEXEC|O_NOFOLLOW);
    if(f<0)return 0;
    ssize_t rc=write(f,buf,n);
    return close(f)==0 && rc==n;
}
