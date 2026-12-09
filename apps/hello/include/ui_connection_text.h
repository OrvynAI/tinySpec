#pragma once
#include "runtime_api.h"
#include "ui_connection_font.h"
/* Native grayscale Inter. Fixed slots keep connection tabs and QR margins intact. */
static inline int ui_connection_draw(const RuntimeApi *api,int x,int y,const char *s,unsigned scale,uint16_t color,uint16_t background)
{
 if(!api->display_draw)return 0;
 if(x<0 || x>=320 || !scale || scale>2)return DISPLAY_INVALID;
 unsigned length=0;while(s[length])length++;
 if(length>64)return DISPLAY_INVALID;
 unsigned width=length*(scale==1?7:12);if(length==1 && width<12)width=12;
 if(width>(unsigned)(320-x))width=320-x;
 if(width>296)width=296;
 if(!width)return 0;
 const UiConnectionGlyph *glyphs[64],*table;const unsigned char *coverage;
 unsigned count,natural=0;
 for(unsigned attempt=0;attempt<1;attempt++) {
  if(scale==2){table=ui_connection_20;coverage=ui_connection_20_alpha;count=sizeof(ui_connection_20)/sizeof(*table);}
  else {table=ui_connection_10;coverage=ui_connection_10_alpha;count=sizeof(ui_connection_10)/sizeof(*table);}
  natural=0;
  for(unsigned k=0;k<length;k++) {
   unsigned code=(unsigned char)s[k];const UiConnectionGlyph *g=0;
   for(unsigned i=0;i<count;i++)if(table[i].code==code){g=table+i;break;}
   if(!g)return DISPLAY_INVALID;
   glyphs[k]=g;natural+=g->width;
  }
  if(natural<=width)break;
 }
 if(natural>width)return DISPLAY_INVALID;
 uint16_t shades[16];
 for(unsigned a=0;a<16;a++) {
  unsigned r=(((color>>11)&31)*a+((background>>11)&31)*(15-a)+7)/15;
  unsigned g=(((color>>5)&63)*a+((background>>5)&63)*(15-a)+7)/15;
  unsigned b=((color&31)*a+(background&31)*(15-a)+7)/15;
  shades[a]=(uint16_t)((r<<11)|(g<<5)|b);
 }
 for(unsigned row=0;row<12*scale;row+=2) {
  if(api->should_stop && api->should_stop())return DISPLAY_STOPPED;
  uint16_t pixels[296*2];for(unsigned i=0;i<width*2;i++)pixels[i]=background;
  unsigned offset=0;
  for(unsigned k=0;k<length;k++) {
   const UiConnectionGlyph *g=glyphs[k];
   for(unsigned dy=0;dy<2;dy++)if(row+dy>=g->top && row+dy<g->top+g->h)
    for(unsigned col=0;col<g->w;col++) {
     unsigned at=(row+dy-g->top)*g->w+col;
     unsigned packed=coverage[g->offset+at/2],alpha=at&1?packed&15:packed>>4;
     pixels[dy*width+offset+g->left+col]=shades[alpha];
    }
   offset+=g->width;
  }
  RuntimeDisplayDraw d={.op=DISPLAY_BITMAP,.x=x,.y=y+(int)row,
   .data.bitmap={.pixels=pixels,.count=width*2,.width=width,.height=2,.stride=width}};
  int e=api->display_draw(&d,sizeof(d));if(e)return e;
 }
 return 0;
}
