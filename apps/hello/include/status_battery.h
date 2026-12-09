#pragma once
#include "runtime_api.h"
#include "ui_battery_font.h"
static inline int rounded(int x,int y,int l,int t,int r,int b,int radius)
{
 if(x<l || x>=r || y<t || y>=b)return 0;
 int cx=x<l+radius?l+radius:x>r-radius?r-radius:x;
 int cy=y<t+radius?t+radius:y>b-radius?b-radius:y;
 int dx=x-cx,dy=y-cy;
 return dx*dx+dy*dy<=radius*radius;
}
static inline int lightning(int x,int y)
{
 static const int px[]={104,64,88,72,128,96};
 static const int py[]={16,64,64,104,48,48};
 int inside=0;
 for(unsigned i=0,j=5;i<6;j=i++)
  if((py[i]>y)!=(py[j]>y) && x<(px[j]-px[i])*(y-py[i])/(py[j]-py[i])+px[i])inside=!inside;
 return inside;
}
/* Choose the higher-contrast monochrome ink from the final RGB565
 * background, including antialiased edges and charging highlights.
 * Linear-light lookup tables avoid floating point in the animation path. */
static inline uint16_t status_battery_ink(uint16_t background)
{
 static const uint16_t linear5[32]={
  0,25,54,95,151,223,311,417,
  542,685,849,1034,1240,1468,1720,1994,
  2293,2616,2964,3338,3738,4165,4619,5100,
  5610,6148,6715,7312,7938,8595,9282,10000
 };
 static const uint16_t linear6[64]={
  0,12,25,37,53,71,93,118,
  147,180,217,257,302,351,405,462,
  525,592,664,740,822,908,1000,1097,
  1199,1307,1419,1538,1662,1791,1927,2068,
  2215,2367,2526,2691,2862,3039,3223,3412,
  3608,3811,4020,4235,4457,4686,4921,5164,
  5413,5668,5931,6201,6478,6762,7053,7351,
  7656,7969,8289,8616,8951,9293,9643,10000
 };
 unsigned luminance=2126U*linear5[(background>>11)&31]+
                    7152U*linear6[(background>>5)&63]+
                     722U*linear5[background&31];
 /* Black/white contrast is equal at relative luminance sqrt(.0525)-.05. */
 return luminance>=17912878U?0:0xffff;
}
static inline void status_battery_pixels(uint16_t pixels[26*16],const RuntimePowerReading *state,int known,uint32_t phase,int show_percent)
{
 int valid=known && (state->flags&RUNTIME_POWER_BATTERY_VALID) && state->percentage<=100;
 int charging=known && (state->flags&RUNTIME_POWER_CHARGING);
 unsigned width=valid?152*state->percentage/100:0;
 unsigned sweep=phase%20;
 /* Four-second eased breathing: emerald -> mint -> emerald. Keep the
  * charge level fixed and the lightning white while the fill changes hue. */
 unsigned breath=phase%40;
 unsigned ramp=(breath<=20?breath:40-breath)*256/20;
 unsigned ease=ramp*ramp*(768-2*ramp)/65536;
 uint16_t charging_tint=RUNTIME_RGB565(24+ease*24/256,184+ease*64/256,56+ease*120/256);
 for(unsigned y=0;y<16;y++)for(unsigned x=0;x<26;x++) {
  unsigned red=0,green=0,blue=0;
  for(unsigned sy=0;sy<4;sy++)for(unsigned sx=0;sx<4;sx++) {
   int xx=(int)x*8+(int)sx*2+1,yy=(int)y*8+(int)sy*2+1;
   int outer=rounded(xx,yy,0,8,184,120,24);
   int inner=rounded(xx,yy,8,16,176,112,16);
   uint16_t pixel=0;
   if((outer && !inner) || rounded(xx,yy,192,40,208,88,8))pixel=valid?0xbdf7:0x630c;
   if(rounded(xx,yy,16,24,168,104,8) && xx<16+(int)width) {
    pixel=charging?charging_tint:state->percentage<=15?0xf800:0xffff;
    /* A soft highlight moves across the actual fill; never animate a false
     * state of charge. The white lightning remains readable throughout. */
    if(charging) {
     int delta=xx-(int)sweep*12+32;
     if(delta<0)delta=-delta;
     if(delta<24)pixel=RUNTIME_RGB565(80+(24-delta)*5,255,100+(24-delta)*5);
    }
   }
   if(charging && outer && lightning(xx,yy))pixel=0xffff;
   red+=(pixel>>11)&31;green+=(pixel>>5)&63;blue+=pixel&31;
  }
  pixels[y*26+x]=(uint16_t)((((red+8)/16)<<11)|(((green+8)/16)<<5)|((blue+8)/16));
 }
 /* Preserve the existing two-digit battery preference and full-charge behavior. */
 if(show_percent && valid && !charging && state->percentage<100) {
  /* Native Inter grayscale strokes over the actual final battery fill. */
  unsigned digits[2]={state->percentage/10,state->percentage%10};
  for(unsigned k=0;k<2;k++)for(unsigned y=0;y<10;y++)for(unsigned x=0;x<6;x++) {
   unsigned at=y*6+x,packed=ui_battery_alpha[digits[k]][at/2];
   unsigned alpha=at&1?packed&15:packed>>4;
   if(!alpha)continue;
   uint16_t *pixel=&pixels[(y+3)*26+6+k*6+x],ink=status_battery_ink(*pixel),bg=*pixel;
   unsigned red=(((ink>>11)&31)*alpha+((bg>>11)&31)*(15-alpha)+7)/15;
   unsigned green=(((ink>>5)&63)*alpha+((bg>>5)&63)*(15-alpha)+7)/15;
   unsigned blue=((ink&31)*alpha+(bg&31)*(15-alpha)+7)/15;
   *pixel=(uint16_t)((red<<11)|(green<<5)|blue);
  }
 }
}
