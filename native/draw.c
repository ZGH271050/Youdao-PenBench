#include "draw.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint32_t code, offset;
    uint8_t w,h;
    int8_t left,top,advance;
} Glyph;

#include "screen_font.h"

uint32_t mix(uint32_t a, uint32_t b, unsigned alpha) {
    if (alpha>=255) return 0xff000000u | b;
    unsigned beta=256-alpha;
    return 0xff000000u | ((((a&0xff00ff)*beta+(b&0xff00ff)*alpha)>>8)&0xff00ff)
                      | ((((a&0x00ff00)*beta+(b&0x00ff00)*alpha)>>8)&0x00ff00);
}

void alpha_pixel(Surface s,int x,int y,uint32_t color,unsigned alpha) {
    if (alpha && (unsigned)x<(unsigned)s.w && (unsigned)y<(unsigned)s.h) {
        uint32_t *p=&s.data[y*s.w+x];
        *p=mix(*p,color,alpha);
    }
}

static void shade(Surface s,int x,int y,float distance,float r,uint32_t color) {
    if (distance<r+.5f) {
        float k=r+.5f-distance;
        alpha_pixel(s,x,y,color,k>=1?255:(unsigned)(255*k));
    }
}

void box(Surface s,int x,int y,int w,int h,int radius,uint32_t color) {
    if (w<=0 || h<=0) return;
    if (radius>w/2) radius=w/2;
    if (radius>h/2) radius=h/2;
    for (int j=0;j<h;j++) {
        if ((unsigned)(y+j)>=(unsigned)s.h) continue;
        int edge=j<radius || j>=h-radius?radius:0;
        int left=x+edge,right=x+w-edge;
        if(left<0)left=0;
        if(right>s.w)right=s.w;
        uint32_t *row=s.data+(y+j)*s.w;
        for(int i=left;i<right;i++)row[i]=0xff000000u|color;
        if (!edge) continue;
        float dy=(j<radius?radius-j:j-h+radius+1)-.5f;
        for(int i=0;i<radius;i++) {
            float dx=radius-i-.5f;
            float d=sqrtf(dx*dx+dy*dy);
            shade(s,x+i,y+j,d,radius,color);
            shade(s,x+w-1-i,y+j,d,radius,color);
        }
    }
}

void dot(Surface s,float x,float y,float radius,uint32_t color) {
    for (int j=(int)(y-radius-1);j<=y+radius+1;j++)
        for (int i=(int)(x-radius-1);i<=x+radius+1;i++)
            shade(s,i,j,sqrtf((i-x)*(i-x)+(j-y)*(j-y)),radius,color);
}

void line(Surface s,float ax,float ay,float bx,float by,float thickness,uint32_t color) {
    float dx=bx-ax,dy=by-ay,n=dx*dx+dy*dy;
    float r=thickness/2;
    if (n<.001f) {dot(s,ax,ay,r,color);return;}
    for(int j=(int)((ay<by?ay:by)-r-1);j<=(ay>by?ay:by)+r+1;j++)
        for(int i=(int)((ax<bx?ax:bx)-r-1);i<=(ax>bx?ax:bx)+r+1;i++) {
            float t=((i-ax)*dx+(j-ay)*dy)/n;
            t=t<0?0:(t>1?1:t);
            float x=i-ax-dx*t,y=j-ay-dy*t;
            shade(s,i,j,sqrtf(x*x+y*y),r,color);
        }
}

static const Glyph *lookup(int size,const char **str) {
    const unsigned char *p=(const unsigned char *)*str;
    unsigned u=*p++;
    if (u>=0xc0) {
        int n=u<0xe0?1:2;
        u &= n==1?31:15;
        while (n-- && (*p&0xc0)==0x80) u=(u<<6)|(*p++&63);
    }
    *str=(const char *)p;
    uint32_t code=size*65536u+u;
    int lo=0,hi=sizeof glyphs/sizeof*glyphs;
    while (lo<hi) {
        int m=(lo+hi)/2;
        if (glyphs[m].code==code) return glyphs+m;
        if (glyphs[m].code<code) lo=m+1;
        else hi=m;
    }
    return NULL;
}

int width(int size,const char *str) {
    int w=0;
    while (*str) {
        const Glyph *g=lookup(size,&str);
        if (g) w+=g->advance;
    }
    return w;
}

void text(Surface s,int x,int mid,int size,uint32_t color,const char *str) {
    int baseline=mid+(size*37+50)/100;
    while (*str) {
        const Glyph *g=lookup(size,&str);
        if (!g) continue;
        const uint8_t *m=glyph_data+g->offset;
        for (int j=0;j<g->h;j++) for (int i=0;i<g->w;i++)
            alpha_pixel(s,x+g->left+i,baseline+g->top+j,color,*m++);
        x+=g->advance;
    }
}
void center(Surface s,int x,int mid,int size,uint32_t color,const char *str) {
    text(s,x-width(size,str)/2,mid,size,color,str);
}
void right(Surface s,int x,int mid,int size,uint32_t color,const char *str) {
    text(s,x-width(size,str),mid,size,color,str);
}


