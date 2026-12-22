#pragma once
#include "runtime_api.h"
#include "connection_ui.h"

static inline uint16_t remote_notice_mix(uint16_t fg, uint16_t bg, unsigned a)
{
 unsigned r=(((fg>>11)&31)*a+((bg>>11)&31)*(15-a)+7)/15;
 unsigned g=(((fg>>5)&63)*a+((bg>>5)&63)*(15-a)+7)/15;
 unsigned b=((fg&31)*a+(bg&31)*(15-a)+7)/15;
 return (uint16_t)((r<<11)|(g<<5)|b);
}

static inline void remote_notice_round_rect(const RuntimeApi *a, int x, int y,
                                            unsigned w, unsigned h, unsigned r,
                                            uint16_t fill, uint16_t border, uint16_t bg)
{
 if(!a->display_draw || w>296)return;
 int rr=(int)(r*r), inner_r=r>1?(int)((r-1)*(r-1)):0;
 for(unsigned row=0;row<h;row+=2) {
  if(a->should_stop && a->should_stop())return;
  unsigned rows=row+2<=h?2:1;
  uint16_t pixels[296*2];
  for(unsigned dy=0;dy<rows;dy++) {
   int py=(int)(row+dy);
   for(unsigned col=0;col<w;col++) {
    int px=(int)col;
    int cx=px<(int)r?(int)r-1-px:px>=(int)(w-r)?px-(int)(w-r):0;
    int cy=py<(int)r?(int)r-1-py:py>=(int)(h-r)?py-(int)(h-r):0;
    uint16_t c=fill;
    if(cx>0 && cy>0) {
     int d2=cx*cx+cy*cy;
     if(d2>rr+4)c=bg;
     else if(d2>=rr-4)c=remote_notice_mix(border,bg,8);
     else if(d2>=inner_r)c=border;
    } else if(col==0 || col+1==w || py==0 || py+1==(int)h) {
     c=border;
    }
    pixels[dy*w+col]=c;
   }
  }
  RuntimeDisplayDraw d={.op=DISPLAY_BITMAP,.x=x,.y=y+(int)row,
   .data.bitmap={.pixels=pixels,.count=w*rows,.width=w,.height=rows,.stride=w}};
  (void)a->display_draw(&d,sizeof(d));
 }
}

static inline void remote_notice_spectrum_bar(const RuntimeApi *a, int x, int y, unsigned w)
{
 if(!a->display_draw || w>296)return;
 static const uint16_t stops[]={0x781f,0x32bf,0x06ff,0x07f0,0x1925};
 uint16_t pixels[296*2];
 for(unsigned col=0;col<w;col++) {
  unsigned pos=col*60/(w>1?w-1:1),seg=pos/15;
  if(seg>3)seg=3;
  uint16_t c=remote_notice_mix(stops[seg+1],stops[seg],pos%15);
  pixels[col]=c;
  pixels[w+col]=remote_notice_mix(c,0,7);
 }
 RuntimeDisplayDraw d={.op=DISPLAY_BITMAP,.x=x,.y=y,
  .data.bitmap={.pixels=pixels,.count=w*2,.width=w,.height=2,.stride=w}};
 (void)a->display_draw(&d,sizeof(d));
}

static inline void remote_notice_dot(const RuntimeApi *a, int x, int y, unsigned side,
                                     uint16_t fg, uint16_t bg)
{
 if(!a->display_draw || side>16)return;
 uint16_t pixels[16*16];
 int half=(int)side-1,r2=(int)(side*side);
 for(unsigned py=0;py<side;py++) {
  int dy=(int)(py*2)-half;
  for(unsigned px=0;px<side;px++) {
   int dx=(int)(px*2)-half,d2=dx*dx+dy*dy;
   uint16_t c=bg;
   if(d2<=r2-6)c=fg;
   else if(d2<=r2+2)c=remote_notice_mix(fg,bg,8);
   pixels[py*side+px]=c;
  }
 }
 RuntimeDisplayDraw d={.op=DISPLAY_BITMAP,.x=x,.y=y,
  .data.bitmap={.pixels=pixels,.count=side*side,.width=side,.height=side,.stride=side}};
 (void)a->display_draw(&d,sizeof(d));
}

static inline void remote_notice_medallion(const RuntimeApi *a, int cx, int cy,
                                           uint16_t accent, uint16_t bg)
{
 if(!a->display_draw)return;
 const unsigned side=68;
 const int half=34;
 const uint16_t halo=remote_notice_mix(accent,bg,2);
 const uint16_t ring=remote_notice_mix(accent,bg,9);
 const uint16_t disc=0x08a4;
 for(unsigned row=0;row<side;row+=2) {
  if(a->should_stop && a->should_stop())return;
  uint16_t pixels[68*2];
  for(unsigned dy=0;dy<2;dy++) {
   int py=(int)(row+dy)-half;
   for(unsigned col=0;col<side;col++) {
    int px=(int)col-half,d2=px*px+py*py;
    uint16_t c=bg;
    if(d2<=24*24)c=disc;
    else if(d2<=26*26)c=ring;
    else if(d2<=33*33)c=halo;
    pixels[dy*side+col]=c;
   }
  }
  RuntimeDisplayDraw d={.op=DISPLAY_BITMAP,.x=cx-half,.y=cy-half+(int)row,
   .data.bitmap={.pixels=pixels,.count=side*2,.width=side,.height=2,.stride=side}};
  (void)a->display_draw(&d,sizeof(d));
 }
}

static inline void remote_notice_moon_icon(const RuntimeApi *a, int x, int y, uint16_t fg, uint16_t bg)
{
 if(!a->display_draw)return;
 uint16_t pixels[12*12];
 for(unsigned py=0;py<12;py++) {
  for(unsigned px=0;px<12;px++) {
   int dx=(int)px*2-11,dy=(int)py*2-11;
   int cx=(int)px*2-15,cy=(int)py*2-9;
   int in_outer=dx*dx+dy*dy<=100;
   int in_cut=cx*cx+cy*cy<=78;
   pixels[py*12+px]=(in_outer && !in_cut)?fg:bg;
  }
 }
 RuntimeDisplayDraw d={.op=DISPLAY_BITMAP,.x=x,.y=y,
  .data.bitmap={.pixels=pixels,.count=144,.width=12,.height=12,.stride=12}};
 (void)a->display_draw(&d,sizeof(d));
}

static inline void remote_notice_power_icon(const RuntimeApi *a, int x, int y, uint16_t fg, uint16_t bg)
{
 if(!a->display_draw)return;
 uint16_t pixels[12*12];
 for(unsigned py=0;py<12;py++) {
  for(unsigned px=0;px<12;px++) {
   int dx=(int)px*2-11,dy=(int)py*2-12,d2=dx*dx+dy*dy;
   int ring=(d2>=54 && d2<=104) && !(dy<-4 && dx>=-4 && dx<=4);
   int stem=(px==5 || px==6) && py>=1 && py<=5;
   pixels[py*12+px]=(ring || stem)?fg:bg;
  }
 }
 RuntimeDisplayDraw d={.op=DISPLAY_BITMAP,.x=x,.y=y,
  .data.bitmap={.pixels=pixels,.count=144,.width=12,.height=12,.stride=12}};
 (void)a->display_draw(&d,sizeof(d));
}

static inline void remote_notice_host_icon(const RuntimeApi *a, int x, int y, uint16_t fg, uint16_t bg)
{
 if(!a->display_draw)return;
 uint16_t pixels[24*24];
 for(unsigned py=0;py<24;py++) {
  for(unsigned px=0;px<24;px++) {
   int frame=(py>=4 && py<=15 && px>=2 && px<=21) &&
             (py<=5 || py>=14 || px<=3 || px>=20);
   int stand=(py>=16 && py<=18 && px>=10 && px<=13) ||
             (py==19 && px>=6 && px<=17);
   pixels[py*24+px]=(frame || stand)?fg:bg;
  }
 }
 RuntimeDisplayDraw d={.op=DISPLAY_BITMAP,.x=x,.y=y,
  .data.bitmap={.pixels=pixels,.count=24*24,.width=24,.height=24,.stride=24}};
 (void)a->display_draw(&d,sizeof(d));
}

static inline unsigned remote_notice_glyph_alpha(const UiConnectionGlyph *g, int gx, int gy)
{
 if(gx<0 || gy<0 || gx>=(int)g->w || gy>=(int)g->h)return 0;
 unsigned at=(unsigned)gy*g->w+(unsigned)gx;
 unsigned packed=ui_connection_10_alpha[g->offset+at/2];
 return at&1?packed&15:packed>>4;
}

static inline void remote_notice_text(const RuntimeApi *a, int x, int y, const char *s,
                                      unsigned scale, uint16_t color, uint16_t bg)
{
 if(!a->display_draw || x<0 || x>=320 || !scale || scale>2)return;
 const UiConnectionGlyph *glyphs[64];
 const unsigned count=sizeof(ui_connection_10)/sizeof(*ui_connection_10);
 unsigned length=0,width=0;
 while(s[length] && length<64) {
  unsigned code=(unsigned char)s[length];
  const UiConnectionGlyph *g=0;
  for(unsigned i=0;i<count;i++)if(ui_connection_10[i].code==code){g=ui_connection_10+i;break;}
  if(!g)return;
  glyphs[length++]=g;
  width+=g->width*scale;
 }
 if(!width || x+(int)width>320 || width>296)return;
 uint16_t shades[16];
 for(unsigned v=0;v<16;v++)shades[v]=remote_notice_mix(color,bg,v);
 for(unsigned row=0;row<12*scale;row+=2) {
  if(a->should_stop && a->should_stop())return;
  uint16_t pixels[296*2];
  for(unsigned i=0;i<width*2;i++)pixels[i]=bg;
  unsigned offset=0;
  for(unsigned k=0;k<length;k++) {
   const UiConnectionGlyph *g=glyphs[k];
   if(scale==1) {
    for(unsigned dy=0;dy<2;dy++)if(row+dy>=g->top && row+dy<g->top+g->h)
     for(unsigned col=0;col<g->w;col++) {
      unsigned alpha=remote_notice_glyph_alpha(g,(int)col,(int)(row+dy-g->top));
      pixels[dy*width+offset+g->left+col]=shades[alpha];
     }
   } else {
    for(unsigned dy=0;dy<2;dy++) {
     int sy=(int)(row+dy)-(int)(g->top*2);
     if(sy<0 || sy>=(int)(g->h*2))continue;
     int gy0=sy>>1,gy1=(sy&1)?gy0+1:gy0;
     for(unsigned col=0;col<g->w*2;col++) {
      int gx0=(int)(col>>1),gx1=(col&1)?gx0+1:gx0;
      unsigned a00=remote_notice_glyph_alpha(g,gx0,gy0);
      unsigned a10=remote_notice_glyph_alpha(g,gx1,gy0);
      unsigned a01=remote_notice_glyph_alpha(g,gx0,gy1);
      unsigned a11=remote_notice_glyph_alpha(g,gx1,gy1);
      unsigned alpha=(a00+a10+a01+a11+2)/4;
      pixels[dy*width+offset+g->left*2+col]=shades[alpha];
     }
    }
   }
   offset+=g->width*scale;
  }
  RuntimeDisplayDraw d={.op=DISPLAY_BITMAP,.x=x,.y=y+(int)row,
   .data.bitmap={.pixels=pixels,.count=width*2,.width=width,.height=2,.stride=width}};
  if(a->display_draw(&d,sizeof(d)))return;
 }
}

static inline void remote_notice_draw(const RuntimeApi *a, int wifi_active, int ble_active)
{
 if(!a->display_draw || !(a->capabilities&RUNTIME_CAP_DISPLAY) || a->should_stop())return;
 if(a->display_fill)(void)a->display_fill(0);

 const uint16_t accent=0x6eff;
 const uint16_t card_bg=0x0862;
 const uint16_t card_border=0x1946;
 const uint16_t pill_bg=0x1145;
 const uint16_t pill_border=0x238a;

 /* Top bar */
 remote_notice_dot(a,12,8,8,accent,0);
 remote_notice_text(a,24,7,"REMOTE CONTROL",1,0x9cf3,0);
 if(wifi_active)
  (void)status_icon_on(a,STATUS_RADIO_RIGHT_X,STATUS_BATTERY_Y,status_wifi_16,16,STATUS_LINKED,0);
 else if(ble_active)
  (void)status_icon_on(a,STATUS_RADIO_RIGHT_X,STATUS_BATTERY_Y,status_bluetooth_16,16,STATUS_LINKED,0);
 connection_battery(a);
 remote_notice_spectrum_bar(a,12,24,296);

 /* Hero card */
 remote_notice_round_rect(a,12,32,296,94,10,card_bg,card_border,0);
 remote_notice_medallion(a,60,79,accent,card_bg);
 if(wifi_active)
  (void)status_icon_on(a,44,63,status_wifi_32,32,accent,0x08a4);
 else if(ble_active)
  (void)status_icon_on(a,44,63,status_bluetooth_32,32,accent,0x08a4);
 else
  remote_notice_host_icon(a,48,67,accent,0x08a4);

 const char *title=wifi_active?"Wi-Fi Link":ble_active?"BLE Link":"USB Link";
 remote_notice_text(a,108,40,title,2,0xffff,card_bg);

 remote_notice_round_rect(a,108,71,106,20,10,pill_bg,pill_border,card_bg);
 remote_notice_dot(a,116,78,6,accent,pill_bg);
 remote_notice_text(a,126,77,"Display Paused",1,accent,pill_bg);

 remote_notice_text(a,108,100,"Enable Page Sync in app",1,0xa554,card_bg);

 /* Bottom action pills */
 remote_notice_round_rect(a,12,134,136,30,8,0x10a3,0x21a7,0);
 remote_notice_moon_icon(a,22,143,accent,0x10a3);
 remote_notice_text(a,40,144,"Click: Sleep",1,0xd6ba,0x10a3);

 remote_notice_round_rect(a,156,134,152,30,8,0x2082,0x6142,0);
 remote_notice_power_icon(a,166,143,0xfb88,0x2082);
 const char *hold_label=(wifi_active || ble_active)?"Hold: Disconnect":"Hold: Exit Remote";
 remote_notice_text(a,184,144,hold_label,1,0xfd20,0x2082);
}
