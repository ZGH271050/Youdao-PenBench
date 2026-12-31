#pragma once
enum {VIDEO_ORIGINAL, VIDEO_BALANCED, VIDEO_SPEED};
enum {VIDEO_GOOD, VIDEO_MISMATCH, VIDEO_INUSE, VIDEO_ERROR};
typedef struct {int mode,error;} Video;
void video_refresh(Video *v);
void video_choose(Video *v,int mode);
