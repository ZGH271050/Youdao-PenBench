// S6 Pro video sink. Rotated planar BT.601 (limited range) -> BGRA in the
// inactive framebuffer, one pass. No audio, UI or mixer control here.
// Offscreen test modes use a private, double-sized RAM buffer, not /dev/fb0.
#define _GNU_SOURCE
#include <arm_neon.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
enum { WIDTH=172, HEIGHT=560, N=WIDTH*HEIGHT, SIZE=N*4, I420=N*3/2 };
typedef struct{int32x4_t lo,hi;} Linear;
static inline Linear color(int16x8_t u,int16x8_t v,int cu,int cv){
    int32x4_t bias=vdupq_n_s32(128-16*298);
    return (Linear){
        vmlal_n_s16(vmlal_n_s16(bias,vget_low_s16(u),cu),vget_low_s16(v),cv),
        vmlal_n_s16(vmlal_n_s16(bias,vget_high_s16(u),cu),vget_high_s16(v),cv)
    };
}
static inline uint8x8_t channel(int16x8_t y,Linear c){
    uint16x4_t l=vqshrun_n_s32(vmlal_n_s16(c.lo,vget_low_s16(y),298),8);
    uint16x4_t h=vqshrun_n_s32(vmlal_n_s16(c.hi,vget_high_s16(y),298),8);
    return vqmovn_u16(vcombine_u16(l,h));
}
static inline uint8x16_t pack(int16x8_t y0,int16x8_t y1,Linear c){
    uint8x8x2_t z=vzip_u8(channel(y0,c),channel(y1,c));
    return vcombine_u8(z.val[0],z.val[1]);
}
static inline void pair16(const uint8_t *y,const uint8_t *uv,uint8_t *out){
    int16x8_t u=vreinterpretq_s16_u16(vsubl_u8(vld1_u8(uv),vdup_n_u8(128)));
    int16x8_t v=vreinterpretq_s16_u16(vsubl_u8(vld1_u8(uv+N/4),vdup_n_u8(128)));
    Linear b=color(u,v,516,0),g=color(u,v,-100,-208),r=color(u,v,0,409);
    for(int row=0;row<2;row++){
        uint8x8x2_t px=vld2_u8(y+row*WIDTH);
        int16x8_t even=vreinterpretq_s16_u16(vmovl_u8(px.val[0])),odd=vreinterpretq_s16_u16(vmovl_u8(px.val[1]));
        uint8x16x4_t data;
        data.val[0]=pack(even,odd,b);
        data.val[1]=pack(even,odd,g);
        data.val[2]=pack(even,odd,r);
        data.val[3]=vdupq_n_u8(255);
        vst4q_u8(out+row*WIDTH*4,data);
    }
}
static void convert(const uint8_t *restrict src,uint8_t *restrict out){
    for(int y=0;y<HEIGHT;y+=2){
        const uint8_t *ys=src+y*WIDTH,*c=src+N+y*WIDTH/4;
        uint8_t *dst=out+4*y*WIDTH;
        for(int x=0;x<=WIDTH-16;x+=16)pair16(ys+x,c+x/2,dst+4*x);
        // The last vector overlaps four pixels, never crosses the row.
        pair16(ys+WIDTH-16,c+WIDTH/2-8,dst+(WIDTH-16)*4);
    }
}
static int limit(int x){x=(x+128)>>8;return x<0?0:x>255?255:x;}
static int verify(uint8_t *frame,uint8_t *buffer){
    uint32_t seed=197;
    for(int i=0;i<9;i++){
        for(int j=0;j<I420;j++){
            seed=1664525u*seed+1013904223u;
            frame[j]=i<3?(j<N?(i==0?16:i==1?235:126):128):seed>>24;
        }
        convert(frame,buffer);
        for(int j=0;j<N;j++){
            int a=(j/WIDTH/2)*(WIDTH/2)+(j%WIDTH)/2;
            int y=298*(frame[j]-16),u=frame[N+a]-128,v=frame[N+a+N/4]-128;
            uint8_t ref[4]={limit(y+516*u),limit(y-100*u-208*v),limit(y+409*v),255};
            if(memcmp(buffer+4*j,ref,4)){fprintf(stderr,"Pixel error %d %d\n",i,j);return 1;}
        }
    }
    fprintf(stderr,"LAB exact=%d pixels BT601 limited\n",9*N);return 0;
}
static double seconds(clockid_t id){
    struct timespec t;clock_gettime(id,&t);return t.tv_sec+t.tv_nsec*1e-9;
}
static int receive(uint8_t *data,size_t len){
    size_t filled=0;
    while(filled<len){
        ssize_t n=read(STDIN_FILENO,data+filled,len-filled);
        if(n==0)return filled?-1:0;
        if(n<0 && errno==EINTR)continue;
        if(n<0)return -1;
        filled+=n;
    }
    return 1;
}
int main(int argc,char **argv){
    int sink=0,dump=0,test=0,i420=0,fps=0;
    for(int i=1;i<argc;i++){
        if(!strcmp(argv[i],"--fps")&&i+1<argc)fps=atoi(argv[++i]);
        else if(!strcmp(argv[i],"--i420"))i420=1;
        else if(!strcmp(argv[i],"--sink"))sink=1;
        else if(!strcmp(argv[i],"--dump"))sink=dump=1;
        else if(!strcmp(argv[i],"--check"))sink=test=1;
        else return 2;
    }
    if(fps<0||fps>60||(!sink && (fps<10 || fps>40)))return 2;
    int fd=-1,page=0;
    uint8_t *fb;
    struct fb_var_screeninfo var={0};
    if(!sink){
        struct fb_fix_screeninfo fix={0};
        fd=open("/dev/fb0",O_RDWR|O_CLOEXEC);if(fd<0)return 3;
        if(ioctl(fd,FBIOGET_FSCREENINFO,&fix) || ioctl(fd,FBIOGET_VSCREENINFO,&var) ||
           var.bits_per_pixel!=32 || var.xres!=170 || var.yres!=HEIGHT ||
           var.xres_virtual!=WIDTH || var.yres_virtual!=2*HEIGHT || fix.line_length!=WIDTH*4 ||
           var.xoffset!=0 || (var.yoffset && var.yoffset!=HEIGHT) || fix.smem_len<2*SIZE ||
           var.blue.offset!=0 || var.green.offset!=8 || var.red.offset!=16){
            fprintf(stderr,"Unsupported fb %ux%u/%ux%u stride=%u len=%u rgb=%u %u %u\n",
                var.xres,var.yres,var.xres_virtual,var.yres_virtual,fix.line_length,fix.smem_len,
                var.red.offset,var.green.offset,var.blue.offset);return 4;
        }
        page=var.yoffset/HEIGHT;
        fb=mmap(NULL,2*SIZE,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
    }else fb=mmap(NULL,2*SIZE,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    uint8_t *frame=malloc(SIZE);
    if(fb==MAP_FAILED||!frame)return 5;
    if(test)return verify(frame,fb);
    double begin=seconds(CLOCK_MONOTONIC),first=0,last=0,late=0,work=0;
    int frames=0,rc=0;
    for(;;){
        int got=receive(frame,i420?I420:SIZE);
        if(!got)break;
        if(got<0){fprintf(stderr,"Incomplete video frame\n");rc=6;break;}
        if(!sink){
            if(ioctl(fd,FBIOGET_VSCREENINFO,&var) || (var.yoffset && var.yoffset!=HEIGHT)){rc=7;break;}
            page=var.yoffset/HEIGHT;
        }
        uint8_t *back=fb+(1-page)*SIZE;
        double t=seconds(CLOCK_MONOTONIC);
        if(i420)convert(frame,back);
        else memcpy(back,frame,SIZE);
        __asm__ volatile(""::"r"(back):"memory");
        work+=seconds(CLOCK_MONOTONIC)-t;
        if(!frames)first=seconds(CLOCK_MONOTONIC);
        double due=fps?first+(double)frames/fps:0;
        if(fps){
            struct timespec target={.tv_sec=(time_t)due,.tv_nsec=(long)((due-(time_t)due)*1e9)};
            while(clock_nanosleep(CLOCK_MONOTONIC,TIMER_ABSTIME,&target,NULL)==EINTR){}
        }
        if(!sink){
            var.yoffset=(1-page)*HEIGHT;var.xoffset=0;
            if(ioctl(fd,FBIOPAN_DISPLAY,&var)){rc=8;break;}
        }else if(dump && fwrite(back,1,SIZE,stdout)!=SIZE){rc=9;break;}
        last=seconds(CLOCK_MONOTONIC);
        if(fps&&last-due>late)late=last-due;
        page=1-page;frames++;
    }
    if(sink||getenv("PB_TIMING"))fprintf(stderr,"LAB sink i420=%d frames=%d fps=%d wall=%.4f output=%.4f cpu=%.4f convert=%.4f late=%.4f rc=%d\n",
        i420,frames,fps,seconds(CLOCK_MONOTONIC)-begin,last-first,seconds(CLOCK_PROCESS_CPUTIME_ID),work,late,rc);
    if(fd>=0)close(fd);
    free(frame);munmap(fb,2*SIZE);
    return rc;
}
