#include "identity.h"
#include <stdio.h>

// Exercise the real matcher without opening /dev/mem or changing the device.
int main(void){
    if(!same_device()){puts("MISMATCH");return 1;}
    if(identity_matches("/proc/device-tree/model","Other",sizeof "Other") ||
       identity_matches("/proc/device-tree/model",PB_BOARD,sizeof PB_BOARD-1) ||
       identity_matches("/proc/device-tree/compatible","cvitek,cv183x",sizeof PB_SOC) ||
       identity_matches("/proc/device-tree/clock-controller/compatible","cvitek,cv183x-clk",sizeof PB_CLOCK) ||
       identity_matches("/proc/version",PB_KERNEL "x",sizeof PB_KERNEL) ||
       identity_matches("/proc/version",PB_KERNEL,sizeof PB_KERNEL-2) ||
       identity_matches("/proc/nonexistent-penbench",PB_KERNEL,sizeof PB_KERNEL-1)){
        puts("FAIL: unexpected match");return 2;
    }
    puts("MATCH: board, SoC, clock, kernel; 7 negative checks passed");
    return 0;
}
