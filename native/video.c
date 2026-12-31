// A per-boot view over one known user-installed launcher. Never overwrite
// the launcher, original fbstream, player data, root filesystem or init files.
#define _GNU_SOURCE
#include "video.h"
#include "clock_hw.h"
#include "video_assets.h"
#include <sys/mount.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#define DIR "/tmp/penbench-8001797697600226-player"
#define DEST "/userdisk/play_fb.sh"
#define LAUNCH DIR "/play_fb.sh"
#define PLAYER DIR "/fbstream"
#define MODE DIR "/mode"
static int directory(void){
    struct stat st;
    return !lstat(DIR,&st)&&S_ISDIR(st.st_mode)&&st.st_uid==geteuid()&&!(st.st_mode&0077);
}
static int same(const char *file,const unsigned char *data,size_t count){
    int fd=open(file,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if(fd<0)return 0;
    struct stat st;
    int match=!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_nlink==1&&
          st.st_uid==geteuid()&&st.st_size==(off_t)count&&!(st.st_mode&0022);
    unsigned char b[1024];
    size_t off=0;
    while(match && off<count){
        size_t n=count-off;if(n>sizeof b)n=sizeof b;
        ssize_t got=read(fd,b,n);
        if(got<1||memcmp(b,data+off,got))match=0;
        else off+=got;
    }
    close(fd);return match;
}
static int own_view(void){
    struct stat a,b;
    return directory() && !lstat(LAUNCH,&a) && !lstat(DEST,&b) &&
           S_ISREG(a.st_mode) && S_ISREG(b.st_mode) && a.st_uid==geteuid() &&
           a.st_nlink==1 && a.st_dev==b.st_dev && a.st_ino==b.st_ino;
}
static int original(void){
    return same(DEST,video_stock,sizeof video_stock) && !access("/userdisk/fbstream",X_OK);
}
static int verified(void){
    return same(LAUNCH,video_enhanced,sizeof video_enhanced) &&
           same(PLAYER,video_sink,sizeof video_sink) && !access(PLAYER,X_OK);
}
static int frame_ok(void){
    int fd=open("/dev/fb0",O_RDONLY|O_CLOEXEC);if(fd<0)return 0;
    struct fb_fix_screeninfo f={0};struct fb_var_screeninfo v={0};
    int good=!ioctl(fd,FBIOGET_FSCREENINFO,&f) && !ioctl(fd,FBIOGET_VSCREENINFO,&v) &&
        v.xres==170 && v.xres_virtual==172 && v.yres==560 && v.yres_virtual==1120 &&
        v.bits_per_pixel==32 && f.line_length==688 && f.smem_len>=770560 &&
        !v.xoffset && (v.yoffset==0 || v.yoffset==560) &&
        v.red.offset==16 && v.green.offset==8 && v.blue.offset==0;
    close(fd);return good;
}
static int put(const char *path,const unsigned char *data,size_t len,int perm){
    char pending[140];
    snprintf(pending,sizeof pending,DIR "/.new-%ld",(long)getpid());
    int fd=open(pending,O_CREAT|O_EXCL|O_WRONLY|O_CLOEXEC|O_NOFOLLOW,perm);
    if(fd<0)return 0;
    int ok=write(fd,data,len)==(ssize_t)len;
    if(close(fd)<0)ok=0;
    if(ok && !rename(pending,path))return 1;
    unlink(pending);return 0;
}
static int selected(void){
    if(same(MODE,(const unsigned char *)"1",1))return VIDEO_BALANCED;
    if(same(MODE,(const unsigned char *)"2",1))return VIDEO_SPEED;
    return VIDEO_ORIGINAL;
}
void video_refresh(Video *v){
    *v=(Video){0};
    if(own_view()){
        v->mode=selected();
        if(!v->mode || !verified())v->error=VIDEO_ERROR;
    }else if(!original())v->error=VIDEO_MISMATCH;
}
void video_choose(Video *v,int mode){
    if((unsigned)mode>VIDEO_SPEED || !same_device()||geteuid()!=0){v->error=VIDEO_MISMATCH;return;}
    int mine=own_view();
    if(!mine&&!original()){v->error=VIDEO_MISMATCH;return;}
    if(!mode){
        if(mine&&umount2(DEST,0)){
            v->error=errno==EBUSY?VIDEO_INUSE:VIDEO_ERROR;return;
        }
        if(!original()){v->error=VIDEO_MISMATCH;return;}
        if(mine && directory()){
            unlink(MODE);unlink(PLAYER);unlink(LAUNCH);rmdir(DIR);
        }
        video_refresh(v);return;
    }
    if(!frame_ok()){v->error=VIDEO_MISMATCH;return;}
    if(mkdir(DIR,0700)&&errno!=EEXIST){v->error=VIDEO_ERROR;return;}
    if(!directory()){v->error=VIDEO_ERROR;return;}
    if(!mine){
        if(!put(PLAYER,video_sink,sizeof video_sink,0700) ||
           !put(LAUNCH,video_enhanced,sizeof video_enhanced,0700)){
            v->error=VIDEO_ERROR;return;
        }
    }
    unsigned char c='0'+mode;
    if(!verified() || !put(MODE,&c,1,0600) || selected()!=mode){v->error=VIDEO_ERROR;return;}
    if(!mine){
        if(!original() || mount(LAUNCH,DEST,NULL,MS_BIND,NULL)){
            v->error=errno==EBUSY?VIDEO_INUSE:VIDEO_ERROR;return;
        }
    }
    video_refresh(v);
    if(v->mode!=mode || v->error!=VIDEO_GOOD){
        if(!mine && own_view())umount2(DEST,0);
        video_refresh(v);v->error=VIDEO_ERROR;
    }
}
