#pragma once
#include <stdio.h>
#define PB_SOC_TEMP "/sys/class/thermal/thermal_zone0/temp"
#define PB_BAT_TEMP "/sys/class/thermal/thermal_zone1/temp"

// Both the confirmation page and stress page use the same raw sensor scales.
// pbclock runs its own protection independently of the user interface.
static inline int read_thermal(const char *path){
    FILE *f=fopen(path,"r");
    if(!f)return -1;
    int raw=-1;
    char trailing;
    int ok=fscanf(f,"%d %c",&raw,&trailing)==1;
    fclose(f);
    return ok?raw:-1;
}
static inline int display_tenths(int raw,int units_per_tenth){
    return raw<0 || raw>=2000*units_per_tenth?-1:raw/units_per_tenth;
}
