#include "../native/bench.c"
#undef NDEBUG
#include <assert.h>
void state_checks(void);
int main(int argc,char **argv){
    state_checks();
    if(argc==2 && !strcmp(argv[1],"--logic-only"))return 0;
    if(argc!=1)return 1;
    Kernel k={0};
    for(int i=0;i<COUNT;i++){
        if(temperature()>=800 || !prepare(&k,i)) return 2;
        batch(&k);
        if(i==INT32_ADD) assert(checksum==6u+LOOPS*32u*16u);
        if(i==SIMD_FP) assert(checksum==0x46800000u);
        if(i==COPY) assert(!memcmp(k.a,k.b,BYTES));
        if(i==CHASE){
            uint32_t p=0;
            for(int j=1;j<=LINES;j++){p=k.a[p];assert((p==0)==(j==LINES));}
        }
        if(i==BLEND) assert(k.b[0]==lerp(0x97979797,k.a[0],(k.a[0]>>24)+1));
        if(i==SCALE) assert(k.b[PIXELS-1]==(k.a[320*180-1]|0xff000000));
        Result r={0};
        measure(&k,14);
        printf("%d: ",i);
        for(int j=0;j<N;j++){r.sample[j]=measure(&k,60);printf("%.4f ",r.sample[j]);}
        summarize(&r,i);
        printf("median %.4f best %.4f T %d\n",r.median,r.best,temperature());
    }
    finish(&k);
    return 0;
}

