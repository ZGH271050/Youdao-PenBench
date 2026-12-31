#pragma once
#include <errno.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
enum { TXT_IDLE, TXT_WARM, TXT_TRANSLATE };
enum { JOB_NONE, JOB_WORK, JOB_DONE, JOB_FAILED, JOB_CANCEL, JOB_MEMORY, JOB_LIMIT, JOB_CLOCK, JOB_OUTPUT, JOB_SCAN };
#define TEXT_FILE "/tmp/penbench-8001797697600226-text"
#define TEXT_MAGIC 0x54425831u
typedef struct {
    uint32_t magic,token;
    int kind,state,n,elapsed,rate,loaded[2],delay[6],stop;
} TextState;
static inline int text_file(int flags){
    int fd=open(TEXT_FILE,flags|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC,0600);
    if(fd<0)return -1;
    struct stat st;
    if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_uid!=geteuid()||st.st_nlink!=1||(st.st_mode&0077)){
        close(fd);return -1;
    }
    return fd;
}
typedef struct{TextState data; uint64_t deadline; int waiting;} TextJob;
void text_refresh(TextJob *j);
void text_begin(TextJob *j,int kind);
void text_stop(TextJob *j);
