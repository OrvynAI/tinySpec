#pragma once
#include "runtime_api.h"
#include "status_icon_assets.h"
#define STATUS_OFF 0x4208
#define STATUS_READY 0xbdf7
#define STATUS_LINKED 0x6eff
/* Opaque two-row RGB565 tiles; no frame buffer or Runtime lease required. */
static inline int status_icon_on(const RuntimeApi *a,int x,int y,const uint8_t *alpha,unsigned side,uint16_t color,uint16_t background)
{
 if(!a->display_draw || !(a->capabilities&RUNTIME_CAP_DISPLAY))return DISPLAY_INVALID;
 if(side!=16 && side!=32)return DISPLAY_INVALID;
 uint16_t shades[16],pixels[64];
 for(unsigned v=0;v<16;v++) {
  unsigned r=(((color>>11)&31)*v+((background>>11)&31)*(15-v)+7)/15;
  unsigned g=(((color>>5)&63)*v+((background>>5)&63)*(15-v)+7)/15;
  unsigned b=((color&31)*v+(background&31)*(15-v)+7)/15;
  shades[v]=(uint16_t)((r<<11)|(g<<5)|b);
 }
 for(unsigned row=0;row<side;row+=2) {
  if(a->should_stop())return DISPLAY_STOPPED;
  for(unsigned i=0;i<side*2;i++) {
   unsigned index=row*side+i,packed=alpha[index/2];
   pixels[i]=shades[index%2?packed&15:packed>>4];
  }
  RuntimeDisplayDraw d={.op=DISPLAY_BITMAP,.x=x,.y=y+(int)row,
   .data.bitmap={pixels,side*2,side,2,side}};
  int e=a->display_draw(&d,sizeof(d));if(e)return e;
 }
 return 0;
}
static inline int status_icon(const RuntimeApi *a,int x,int y,const uint8_t *alpha,unsigned side,uint16_t color)
{return status_icon_on(a,x,y,alpha,side,color,0);}
