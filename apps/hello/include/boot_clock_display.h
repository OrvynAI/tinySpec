/* App startup 3-second clock confirmation screen with subtle animations.
 * Reuses anti-aliased fonts and color helpers from charging_display.h. */
#include "rtc_model.h"

static void boot_clock_font(unsigned size,const UiAaGlyph **table,unsigned *count)
{
 if(size==72){*table=ui_font_72;*count=sizeof(ui_font_72)/sizeof(*ui_font_72);}
 else if(size==20){*table=ui_font_20;*count=sizeof(ui_font_20)/sizeof(*ui_font_20);}
 else if(size==16){*table=ui_font_16;*count=sizeof(ui_font_16)/sizeof(*ui_font_16);}
 else if(size==12){*table=ui_font_12_aa;*count=sizeof(ui_font_12_aa)/sizeof(*ui_font_12_aa);}
 else {*table=ui_font_10_aa;*count=sizeof(ui_font_10_aa)/sizeof(*ui_font_10_aa);}
}

static unsigned boot_clock_width(const char *s,unsigned size)
{
 const UiAaGlyph *table;unsigned count,width=0;
 boot_clock_font(size,&table,&count);
 for(;*s;s++)for(unsigned i=0;i<count;i++)if(table[i].code==(uint8_t)*s){width+=table[i].width;break;}
 return width;
}

static unsigned boot_clock_text(ChargeGlyph *out,unsigned n,int x,int y,const char *s,unsigned size,uint16_t color)
{
 const UiAaGlyph *table;unsigned count;
 boot_clock_font(size,&table,&count);
 for(;*s && n<128;s++)for(unsigned i=0;i<count;i++)if(table[i].code==(uint8_t)*s){
  out[n++]=(ChargeGlyph){.g=table+i,.cursor=table[i].offset,.x=x,.y=y,.color=color};
  x+=table[i].width;break;
 }
 return n;
}

static inline uint16_t boot_clock_bg(int x,int y)
{
 (void)x;(void)y;
 return 0x0021;
}

/* 4x4 subpixel coverage for an anti-aliased disc centered at (cx, cy) with radius_q4 (in 1/16 px). */
static uint16_t boot_clock_disc(uint16_t bg,uint16_t fg,int x,int y,int cx_q4,int cy_q4,int r_q4,unsigned strength)
{
 int r2=r_q4*r_q4;
 unsigned cov=0;
 for(int sy=0;sy<4;sy++)for(int sx=0;sx<4;sx++) {
  int dx=x*16+sx*4+2-cx_q4;
  int dy=y*16+sy*4+2-cy_q4;
  if(dx*dx+dy*dy<=r2)cov++;
 }
 if(!cov)return bg;
 unsigned a=(cov*strength+8)/16;
 return a?charge_mix(fg,bg,a):bg;
}

/* Smooth rounded pill bar at x=[40,280), y=[151,156), height 5px. */
static uint16_t boot_clock_bar_pixel(uint16_t bg,int x,int y,unsigned fill_q8,unsigned fade)
{
 enum { BAR_X0=40, BAR_X1=280, BAR_CY_Q4=153*16+8, BAR_R_Q4=40 }; /* radius 2.5px */
 int cx_q4=x*16+8;
 int clamp_x=cx_q4<BAR_X0*16+BAR_R_Q4?BAR_X0*16+BAR_R_Q4:
             cx_q4>BAR_X1*16-BAR_R_Q4?BAR_X1*16-BAR_R_Q4:cx_q4;
 int r2=BAR_R_Q4*BAR_R_Q4;
 unsigned track_cov=0, fill_cov=0;
 int tip_q4=BAR_X0*16+(int)((fill_q8+8)>>4);
 for(int sy=0;sy<4;sy++)for(int sx=0;sx<4;sx++) {
  int px=x*16+sx*4+2, py=y*16+sy*4+2;
  int dx=px-clamp_x, dy=py-BAR_CY_Q4;
  if(dx*dx+dy*dy<=r2) {
   track_cov++;
   if(px<=tip_q4)fill_cov++;
  }
 }
 if(!track_cov)return bg;
 uint16_t track=charge_mix(0x18c4,bg,(track_cov*fade+8)/16);
 if(!fill_cov || !fill_q8)return track;
 uint16_t hue=charge_spectrum_color((unsigned)(x-BAR_X0)*319U/(BAR_X1-BAR_X0));
 int dist_tip=tip_q4-cx_q4;
 if(dist_tip>=0 && dist_tip<128) {
  unsigned spark=(unsigned)(128-dist_tip)*10/128;
  hue=charge_mix(0xffff,hue,spark);
 }
 return charge_mix(hue,track,(fill_cov*fade+8)/16);
}

static int boot_clock_emit_rect(const RuntimeApi *api,int x0,int y0,int w,int h,
                                const uint16_t *pixels,int stream)
{
 if(stream) {
  RuntimeDisplayRegion region={.x=x0,.y=y0,.width=w,.height=h};
  if(api->display_stream_begin(&region,sizeof(region)))return -1;
  int sent=0;
  while(sent<h) {
   if(api->should_stop && api->should_stop()){(void)api->display_stream_end();return -1;}
   RuntimeDisplayBuffer buf;
   if(api->display_stream_acquire(&buf,sizeof(buf))){(void)api->display_stream_end();return -1;}
   unsigned rows=buf.rows;
   if(rows>(unsigned)(h-sent))rows=(unsigned)(h-sent);
   for(unsigned r=0;r<rows;r++) {
    uint16_t *dst=buf.pixels+r*buf.stride;
    const uint16_t *src=pixels+(sent+(int)r)*w;
    for(int c=0;c<w;c++)dst[c]=src[c];
   }
   if(api->display_stream_submit(buf.token,rows)){(void)api->display_stream_end();return -1;}
   sent+=(int)rows;
  }
  return api->display_stream_end();
 }
 for(int r=0;r<h;r+=4) {
  int rows=h-r>4?4:h-r;
  RuntimeDisplayDraw d={.op=DISPLAY_BITMAP,.x=x0,.y=y0+r,
   .data.bitmap={.pixels=pixels+r*w,.count=(uint32_t)(w*rows),.width=w,.height=rows,.stride=w}};
  if(api->display_draw(&d,sizeof(d)))return -1;
 }
 return 0;
}

#if defined(__GNUC__) && !defined(__clang__)
__attribute__((optimize("O3")))
#endif
void spectrum_display_boot_clock(const RuntimeApi *api,int64_t utc_ms,int32_t tz_min,
                                 int rtc_valid_flag,uint32_t elapsed_ms,uint32_t duration_ms,
                                 int armed,const RuntimePowerReading *power,int power_known,int force)
{
 static int painted,prev_armed,prev_bat_key,prev_colon_x,prev_valid;
 static unsigned prev_countdown,prev_fade;
 static uint32_t prev_sec,last_anim;
 if(!api || !api->display_draw || !(api->capabilities&RUNTIME_CAP_DISPLAY))return;
 if(force)painted=0;
 if(!duration_ms)duration_ms=5000;
 if(elapsed_ms>duration_ms)elapsed_ms=duration_ms;
 uint32_t remaining=duration_ms-elapsed_ms;
 unsigned countdown=remaining?(remaining+999)/1000:1;
 unsigned fade=elapsed_ms>=210?15:(unsigned)(4+elapsed_ms*11/210);
 uint32_t sub_ms=0;
 int time_valid=rtc_valid_flag && rtc_valid(utc_ms);
 uint32_t sec=time_valid?rtc_u64_div1000((uint64_t)utc_ms,&sub_ms):0;

 int bat_valid=power_known && power && (power->flags&RUNTIME_POWER_BATTERY_VALID) && power->percentage<=100;
 int charging=power_known && power && (power->flags&RUNTIME_POWER_USB) && (power->flags&RUNTIME_POWER_CHARGING);
 int bat_key=bat_valid?(int)power->percentage|(charging<<8):-1;

 int full=!painted || fade!=prev_fade || sec!=prev_sec || countdown!=prev_countdown ||
          armed!=prev_armed || bat_key!=prev_bat_key || time_valid!=prev_valid;
 if(!full && (uint32_t)(elapsed_ms-last_anim)<30)return;

 /* Breathing phase (cosine-like wave, 0..15) for colon and status dot. */
 static const uint8_t pulse_lut[32]={
  15,15,14,14,13,12,11,10, 9, 8, 7, 6, 6, 5, 5, 5,
   5, 5, 5, 6, 6, 7, 8, 9,10,11,12,13,14,14,15,15
 };
 unsigned phase_ms=time_valid?(unsigned)sub_ms:(unsigned)(elapsed_ms%1000);
 unsigned colon_a=pulse_lut[(phase_ms*32/1000)&31]*fade/15;
 unsigned dot_hue_x=(elapsed_ms*319/3000)%320;
 uint16_t dot_color=charge_spectrum_color(dot_hue_x);
 unsigned fill_q8=(uint32_t)(remaining*240U*256U)/duration_ms;

 int stream=api->size>=offsetof(RuntimeApi,display_stream_end)+sizeof(api->display_stream_end) &&
  api->display_stream_begin &&
  api->display_stream_acquire && api->display_stream_submit && api->display_stream_end;

 if(!full) {
  /* Fast partial updates: header dot, breathing colon, and smooth countdown bar. */
  uint16_t strip[248*9];
  /* 1. Header breathing spectrum dot (x=18..26, y=14..22) */
  for(int dy=0;dy<9;dy++)for(int dx=0;dx<9;dx++) {
   int x=18+dx,y=14+dy;
   strip[dy*9+dx]=boot_clock_disc(boot_clock_bg(x,y),dot_color,x,y,22*16+8,18*16+4,40,14);
  }
  if(boot_clock_emit_rect(api,18,14,9,9,strip,stream))return;
  /* 2. Breathing colon dots (x=colon_x-6..colon_x+6, y=51..85) */
  if(prev_colon_x>=6 && prev_colon_x+6<=320) {
   uint16_t col_buf[12*34];
   uint16_t col_fg=prev_valid?0x76ff:0x5b8f;
   for(int dy=0;dy<34;dy++)for(int dx=0;dx<12;dx++) {
    int x=prev_colon_x-6+dx,y=51+dy;
    uint16_t bg=boot_clock_bg(x,y);
    bg=boot_clock_disc(bg,col_fg,x,y,prev_colon_x*16,58*16,52,colon_a);
    bg=boot_clock_disc(bg,col_fg,x,y,prev_colon_x*16,78*16,52,colon_a);
    col_buf[dy*12+dx]=bg;
   }
   if(boot_clock_emit_rect(api,prev_colon_x-6,51,12,34,col_buf,stream))return;
  }
  /* 3. Shrinking spectrum countdown bar (x=36..284, y=150..158) */
  for(int dy=0;dy<9;dy++)for(int dx=0;dx<248;dx++) {
   int x=36+dx,y=150+dy;
   strip[dy*248+dx]=boot_clock_bar_pixel(boot_clock_bg(x,y),x,y,fill_q8,15);
  }
  if(boot_clock_emit_rect(api,36,150,248,9,strip,stream))return;
  last_anim=elapsed_ms;
  return;
 }

 /* Full-frame composition. */
 rtc_calendar_t cal={0};
 int has_cal=rtc_valid_flag && rtc_decode_local(utc_ms,tz_min,&cal);
 char hh[3]={'-','-',0},mm[3]={'-','-',0},ss[3]={0};
 char date_str[16]="";
 const char *wday_str="";
 if(has_cal) {
  static const char *const wdays[7]={"Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"};
  hh[0]=(char)('0'+cal.hour/10); hh[1]=(char)('0'+cal.hour%10);
  mm[0]=(char)('0'+cal.minute/10); mm[1]=(char)('0'+cal.minute%10);
  ss[0]=(char)('0'+cal.second/10); ss[1]=(char)('0'+cal.second%10);
  date_str[0]=(char)('0'+(cal.year/1000)%10);
  date_str[1]=(char)('0'+(cal.year/100)%10);
  date_str[2]=(char)('0'+(cal.year/10)%10);
  date_str[3]=(char)('0'+cal.year%10);
  date_str[4]='-';
  date_str[5]=(char)('0'+cal.month/10);
  date_str[6]=(char)('0'+cal.month%10);
  date_str[7]='-';
  date_str[8]=(char)('0'+cal.day/10);
  date_str[9]=(char)('0'+cal.day%10);
  date_str[10]=0;
  wday_str=wdays[cal.wday%7];
 }

 ChargeGlyph glyphs[128];unsigned n=0;
 uint16_t c_brand=charge_mix(0x8492,0x0021,fade);
 uint16_t c_hero=charge_mix(has_cal?0xf7be:0x5b8f,0x0021,fade);
 uint16_t c_sec=charge_mix(0x9657,0x0021,fade);
 uint16_t c_date=charge_mix(0xc67a,0x0021,fade);
 uint16_t c_wday=charge_mix(0x875f,0x0021,fade);
 uint16_t c_hint=charge_mix(0x7451,0x0021,fade);

 /* Top-left brand */
 n=boot_clock_text(glyphs,n,31,14,"tinySpec",10,c_brand);

 /* Top-right battery percentage (next to capsule at x=277..297) */
 uint16_t bat_color=charging?0x07ff:bat_valid && power->percentage<=20?0xfd65:0x97da;
 if(bat_valid) {
  char pct[6];
  char *p=number(pct,power->percentage);
  *p++='%';*p=0;
  unsigned pw=boot_clock_width(pct,10);
  n=boot_clock_text(glyphs,n,271-(int)pw,14,pct,10,charge_mix(bat_color,0x0021,fade));
 }

 /* Hero clock: optically center HH : MM, with SS tucked to the right. */
 unsigned w_hh=boot_clock_width(hh,72);
 unsigned w_mm=boot_clock_width(mm,72);
 unsigned colon_gap=20;
 int colon_x=has_cal?148:160;
 int hx=colon_x-(int)colon_gap/2-(int)w_hh;
 n=boot_clock_text(glyphs,n,hx,32,hh,72,c_hero);
 n=boot_clock_text(glyphs,n,hx+(int)w_hh+(int)colon_gap,32,mm,72,c_hero);
 if(has_cal)n=boot_clock_text(glyphs,n,hx+(int)w_hh+(int)colon_gap+(int)w_mm+8,76,ss,20,c_sec);

 /* Date + accent dot + Weekday */
 int sep_dot_x=-1;
 if(has_cal) {
  unsigned wd=boot_clock_width(date_str,16);
  unsigned ww=boot_clock_width(wday_str,16);
  unsigned gap=16;
  int dx=(320-(int)(wd+gap+ww))/2;
  sep_dot_x=dx+(int)wd+(int)gap/2;
  n=boot_clock_text(glyphs,n,dx,108,date_str,16,c_date);
  n=boot_clock_text(glyphs,n,dx+(int)wd+(int)gap,108,wday_str,16,c_wday);
 } else {
  const char *msg="RTC not synced";
  unsigned mw=boot_clock_width(msg,12);
  n=boot_clock_text(glyphs,n,(320-(int)mw)/2,110,msg,12,c_hint);
 }

 /* Countdown hint */
 char hint[40];
 const char *prefix=armed?"Press key to start - ":"Release key - ";
 unsigned plen=0;
 while(prefix[plen]){hint[plen]=prefix[plen];plen++;}
 hint[plen++]=(char)('0'+(countdown%10));
 hint[plen++]='s';
 hint[plen]=0;
 unsigned hw=boot_clock_width(hint,10);
 n=boot_clock_text(glyphs,n,(320-(int)hw)/2,133,hint,10,c_hint);

 /* Stream all 172 rows */
 if(stream) {
  RuntimeDisplayRegion region={.x=0,.y=0,.width=320,.height=172};
  if(api->display_stream_begin(&region,sizeof(region)))return;
 }
 uint16_t bitmap[320*4];
 uint16_t col_fg=has_cal?0x76ff:0x5b8f;
 uint16_t sep_fg=charge_mix(0x4eff,0x0021,fade);
 uint16_t bat_border=charge_mix(0x6b90,0x0021,fade);
 uint16_t bat_fill=charge_mix(bat_color,0x0021,fade);
 unsigned bat_inner_w=bat_valid?(power->percentage*14+50)/100:0;
 if(bat_valid && power->percentage>0 && !bat_inner_w)bat_inner_w=1;

 for(unsigned row=0;row<172;) {
  if(api->should_stop && api->should_stop())goto fail;
  uint16_t *pixels=bitmap;
  unsigned rows=4,stride=320;
  RuntimeDisplayBuffer buffer;
  if(stream) {
   if(api->display_stream_acquire(&buffer,sizeof(buffer)))goto fail;
   pixels=buffer.pixels;stride=buffer.stride;rows=buffer.rows;
   if(rows>172-row)rows=172-row;
   if(!rows)goto fail;
  }
  for(unsigned dy=0;dy<rows;dy++) {
   int y=(int)(row+dy);
   uint16_t *line=pixels+dy*stride;
   for(int x=0;x<320;x++) {
    uint16_t bg=boot_clock_bg(x,y);
    if(y>=14 && y<=22 && x>=18 && x<=26)
     bg=boot_clock_disc(bg,dot_color,x,y,22*16+8,18*16+4,40,14*fade/15);
    if(bat_valid && y>=14 && y<=22 && x>=277 && x<=297) {
     if(x>=277 && x<=294) {
      if(y==14 || y==22 || x==277 || x==294)bg=bat_border;
      else if(y>=16 && y<=20 && x>=279 && x<279+(int)bat_inner_w)bg=bat_fill;
     } else if(x>=296 && x<=297 && y>=16 && y<=20)bg=bat_border;
    }
    if(y>=51 && y<85 && x>=colon_x-6 && x<colon_x+6) {
     bg=boot_clock_disc(bg,col_fg,x,y,colon_x*16,58*16,52,colon_a);
     bg=boot_clock_disc(bg,col_fg,x,y,colon_x*16,78*16,52,colon_a);
    }
    if(sep_dot_x>=0 && y>=112 && y<=120 && x>=sep_dot_x-4 && x<=sep_dot_x+4)
     bg=boot_clock_disc(bg,sep_fg,x,y,sep_dot_x*16,116*16,32,14);
    if(y>=150 && y<=158 && x>=36 && x<284)
     bg=boot_clock_bar_pixel(bg,x,y,fill_q8,fade);
    line[x]=bg;
   }
  }
  for(unsigned k=0;k<n;k++) {
   ChargeGlyph *g=&glyphs[k];
   for(unsigned dy=0;dy<rows;dy++) {
    int y=(int)(row+dy)-g->y-g->g->top;
    if(y<0 || y>=g->g->h)continue;
    for(unsigned col=0;col<g->g->w;col++) {
     if(!g->remaining){unsigned v=ui_aa_coverage[g->cursor++];g->remaining=(v>>4)+1;g->alpha=v&15;}
     int x=g->x+g->g->left+col;
     if(x>=0 && x<320){uint16_t *px=&pixels[dy*stride+x];*px=charge_mix(g->color,*px,g->alpha);}
     g->remaining--;
    }
   }
  }
  if(stream) {
   if(api->display_stream_submit(buffer.token,rows))goto fail;
  } else {
   RuntimeDisplayDraw d={.op=DISPLAY_BITMAP,.x=0,.y=(int)row,
    .data.bitmap={.pixels=pixels,.count=(uint32_t)(320*rows),.width=320,.height=rows,.stride=320}};
   if(api->display_draw(&d,sizeof(d)))goto fail;
  }
  row+=rows;
 }
 if(stream && api->display_stream_end())goto fail;
 painted=1;prev_fade=fade;prev_sec=sec;prev_countdown=countdown;
 prev_armed=armed;prev_bat_key=bat_key;prev_colon_x=colon_x;prev_valid=time_valid;
 last_anim=elapsed_ms;
 return;

fail:
 if(stream)(void)api->display_stream_end();
 painted=0;
}
