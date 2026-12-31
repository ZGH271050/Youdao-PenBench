#pragma once
// Read-only, reclaimable file cache. No mlock, process injection or system tuning.
#include <unistd.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define EN_MODEL "/oem/YoudaoDictPen/output/nmt/transformer_e2c/"
#define ZH_MODEL "/oem/YoudaoDictPen/output/nmt/transformer_c2e/"
typedef struct {const char *path; off_t len;int zh;} Source;
static const Source pages[]={
    {EN_MODEL "e2c_qt_225_qsh32.bin",59323456,0},
    {EN_MODEL "en-cn.vocab.bin",1839646,0},
    {EN_MODEL "encn.codec.bin",1192209,0},
    {EN_MODEL "en-case.vocab.bin",6714,0},
    {ZH_MODEL "model-140000-qsh64.bin",53283520,1},
    {ZH_MODEL "en.vocab.bin",1859622,1},
    {ZH_MODEL "cnen.codec.bin",1195957,1},
    {ZH_MODEL "lang_resource/Dic/jieba.dict.utf8.bin",1617607,1},
    {ZH_MODEL "lang_resource/chnWordSegVocab",1798807,1},
    {ZH_MODEL "truecase.vocab.bin",6714,1},
};
#define NSRC (sizeof pages/sizeof pages[0])
static int source_fd(unsigned index){
    if(index>=NSRC)return -1;
    int fd=open(pages[index].path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
    if(fd<0)return -1;
    struct stat st;
    if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size!=pages[index].len) {
        close(fd);return -1;
    }
    return fd;
}
static int resident(int fd,off_t len){
    if(len<=0 || len>64*1024*1024 || sysconf(_SC_PAGESIZE)!=4096)return -1;
    unsigned char flags[16384];
    void *p=mmap(NULL,len,PROT_READ,MAP_PRIVATE,fd,0);
    if(p==MAP_FAILED)return -1;
    int n=0;
    if(mincore(p,len,flags)) n=-1;
    else for(int i=0;i<(len+4095)/4096;i++)n+=flags[i]&1;
    munmap(p,len);
    return n;
}
// A callback may cancel in between 256 KiB reads.
static int warm_files(int zh,int (*allow)(void)){
    int n=0;
    size_t cap=256*1024;
    void *buf=malloc(cap);
    if(!buf)return -1;
    for(unsigned i=0;i<NSRC;i++){
        if(pages[i].zh!=zh)continue;
        int fd=source_fd(i);
        if(fd<0){n=-1;break;}
        off_t len=pages[i].len;
        int cached=resident(fd,len);
        if(cached<(len+4095)/4096){
            posix_fadvise(fd,0,0,POSIX_FADV_SEQUENTIAL);
            while(len>0){
                if(allow && !allow()){n=-2;break;}
                ssize_t got=read(fd,buf,(off_t)cap<len?cap:(size_t)len);
                if(got<=0){n=-1;break;}
                n+=got;len-=got;
            }
        }
        close(fd);
        if(n<0)break;
    }
    free(buf);return n;
}
