/* Page 9: paired, App-owned measurements; Runtime owns acquisition/CNN. */
#include "glass_photopic.h"
/* Freestanding App has no libgcc division helpers. Shift/subtract is bounded. */
static uint64_t glass_div(uint64_t n,uint64_t d)
{
 if(!d)return 0;
 uint64_t q=0,r=0;
 for(unsigned i=64;i;i--){unsigned carry=(unsigned)(r>>63);r=(r<<1)|((n>>(i-1))&1);if(carry || r>=d){r-=d;q|=1ULL<<(i-1);}}
 return q;
}
typedef struct {
 uint16_t spd[51];
 uint64_t photopic,blue,nir,uv;
 int32_t u,v;
 uint32_t lux,stamp,model,calibration;
 unsigned uv_valid;
} GlassSample;
static GlassSample glass_reference,glass_current;
/* 0 live reference preview, 1 lock next reference, 4 live transmission. */
static unsigned glass_state;
static uint32_t glass_requested;
static const char *glass_notice;
static unsigned glass_live_valid,glass_frozen;
static uint32_t glass_poll_at;
static int glass_panel_stage=-1;
static unsigned glass_redraw;
static uint32_t glass_frame_ms,glass_geometry_ms,glass_transfer_ms;
static uint16_t color(unsigned);
static void perf_frame(const RuntimeApi *,uint32_t,uint32_t,uint32_t,uint32_t);
static int glass_read(const RuntimeApi *api,GlassSample *out)
{
 if(api->version<0x1001f || api->size<offsetof(RuntimeApi,spectrum_cached)+sizeof(api->spectrum_cached) || !api->spectrum_cached || !api->sensor_cached)return 0;
 RuntimeSpectrum s;RuntimeSensorReading c,r,u;
 if(api->spectrum_cached(&s,sizeof(s)) || !s.valid ||
    api->sensor_cached(RUNTIME_SENSOR_COLOR,&c,sizeof(c)) || c.count<13 ||
    api->sensor_cached(RUNTIME_SENSOR_SPECTRAL,&r,sizeof(r)) || r.count<4 ||
    c.timestamp_ms!=s.timestamp_ms || r.timestamp_ms!=s.timestamp_ms ||
    ((glass_state==1 || glass_state==4) && (int32_t)(s.timestamp_ms-glass_requested)<=0) ||
    (uint32_t)(api->millis()-s.timestamp_ms)>2000 ||
    ((c.flags|r.flags|s.flags)&RUNTIME_SENSOR_SATURATED) ||
    !c.values[11] || c.values[11]==UINT32_MAX || !c.values[12])return 0;
 int64_t x=c.values[0],y=c.values[1],den=-2*x+12*y+3000000;
 if(x<=0 || y<=0 || x+y>=1000000 || den<=0)return 0;
 *out=(GlassSample){.lux=c.values[11],.stamp=s.timestamp_ms,.model=s.model_id,.calibration=c.values[12],.u=(int32_t)(glass_div(4000000ULL*x,(uint64_t)den)),.v=(int32_t)(glass_div(9000000ULL*y,(uint64_t)den))};
 for(unsigned i=0;i<401;i++) {
  if(!(i&7))out->spd[i/8]=s.values[i];
  out->photopic+=(uint64_t)s.values[i]*glass_photopic[i]*((i==0 || i==400)?1:2);
  if(i>=20 && i<=120)out->blue+=s.values[i]*((i==20 || i==120)?1U:2U);
 }
 if(out->photopic<=0 || !r.integration_us || !r.gain_milli)return 0;
 /* Narrow NIR channel, not a total solar/thermal rejection estimate. */
 if(r.values[3]>=20)out->nir=glass_div(glass_div((uint64_t)r.values[3]*1000000000000ULL,r.integration_us),r.gain_milli);
 if(runtime_has_uv(api) && !api->sensor_cached(RUNTIME_SENSOR_UV,&u,sizeof(u)) && u.count &&
    !(u.flags&RUNTIME_SENSOR_SATURATED) && u.integration_us && u.gain_milli &&
    (glass_state==0 || (int32_t)(u.timestamp_ms-glass_requested)>0) &&
    (uint32_t)(api->millis()-u.timestamp_ms)<2000) {
  out->uv_valid=1;
  out->uv=u.values[0]>=20?glass_div(glass_div((uint64_t)u.values[0]*1000000000000ULL,u.integration_us),u.gain_milli):0;
 }
 return 1;
}
static void glass_value(const RuntimeApi *api,unsigned row,int64_t value,int valid,int delta)
{
 char b[24],*p=b;
 if(!valid){*p++='-';*p++='-';}
 else if(delta) {
  unsigned n=(unsigned)((value+50)/100);
  *p++='0';*p++='.';for(unsigned d=1000;d;d/=10)*p++=(char)('0'+n/d%10);
 } else {
  if(value<0){*p++='-';value=-value;}
  if(value>9999)value=9999;
  unsigned n=(unsigned)value;p=number(p,n/10);*p++='.';*p++=(char)('0'+n%10);*p++='%';
 }
 *p=0;(void)ui_field_aligned(api,244,30+row*24,b,0xffff,16,64,2);
}
/* Q16 amplitude ratio: lux ratio / photopic shape ratio, bounded for plotting. */
static uint32_t glass_scale(void)
{
 uint64_t a=glass_current.photopic/65535+1,b=glass_reference.photopic/65535+1;
 uint64_t ratio=glass_div((uint64_t)glass_current.lux*65536,glass_reference.lux);
 if(ratio>6553600)ratio=6553600;
 ratio=glass_div(ratio*b,a);return ratio>6553600?6553600:(uint32_t)ratio;
}
/* Reuse the main spectrum page geometry workspace: mutually exclusive pages.
 * Four horizontal samples with analytical vertical coverage, Q8 coordinates. */
static unsigned glass_sqrt(unsigned n)
{
 unsigned r=0,bit=1U<<30;
 while(bit>n)bit>>=2;
 while(bit){if(n>=r+bit){n-=r+bit;r=(r>>1)+bit;}else r>>=1;bit>>=2;}
 return r;
}
static int glass_tangent(int a,int b)
{
 if(!a || !b || (a<0)!=(b<0))return 0;
 return (2*a*b)/(a+b);
}
static void glass_geometry(const GlassSample *s,unsigned offset,uint32_t scale,uint64_t peak)
{
 int nodes[51];
 for(unsigned i=0;i<51;i++)nodes[i]=(int)glass_div((uint64_t)s->spd[i]*scale*104*256,peak<<16);
 for(unsigned i=0;i<50;i++) {
  int a=nodes[i],b=nodes[i+1],prev=i?nodes[i-1]:a,next=i<49?nodes[i+2]:b;
  int m=glass_tangent(a-prev,b-a),n=glass_tangent(b-a,next-b);
  curve[i]=(CurveSegment){2*a-2*b+m+n,-3*a+3*b-2*m-n,m,a};
 }
 for(unsigned sample=0;sample<188*4;sample++) {
  unsigned q=sample*50*256/(188*4-1),i=q>>8,t=q&255;
  int v;
  if(i>=50)v=nodes[50];
  else {
   const CurveSegment *c=&curve[i];
   v=((((((c->a*(int)t)>>8)+c->b)*(int)t>>8)+c->c)*(int)t>>8)+c->d;
   int a=nodes[i],b=nodes[i+1],lo=a<b?a:b,hi=a>b?a:b;
   if(v<lo)v=lo;
   if(v>hi)v=hi;
  }
  stroke_center[offset+sample]=(uint16_t)(110*256-v);
 }
 for(unsigned sample=0;sample<188*4;sample++) {
  int before=stroke_center[offset+(sample?sample-1:sample)];
  int after=stroke_center[offset+(sample+1<188*4?sample+1:sample)];
  int slope=(after-before)*2;
  if(slope>32767)slope=32767;
  if(slope< -32767)slope= -32767;
  stroke_lo[offset+sample]=(uint16_t)(glass_sqrt(65536U+(unsigned)(slope*slope))*3/4);
 }
 /* Per-column bounds skip coverage math outside each 1.5px stroke. */
 for(unsigned x=0;x<188;x++) {
  unsigned low=65535,high=0;
  for(unsigned k=0;k<4;k++) {
   unsigned i=offset+x*4+k;
   unsigned a=stroke_center[i]>stroke_lo[i]?stroke_center[i]-stroke_lo[i]:0;
   unsigned b=stroke_center[i]+stroke_lo[i];
   if(a<low)low=a;
   if(b>high)high=b;
  }
  unsigned slot=x*4+(offset?2:0);
  stroke_hi[slot]=(uint16_t)(low>>8);stroke_hi[slot+1]=(uint16_t)(high>>8);
 }
}
static uint16_t glass_blend(uint16_t bg,uint16_t fg,unsigned a)
{
 unsigned r=(((bg>>11)&31)*(256-a)+((fg>>11)&31)*a)>>8;
 unsigned g=(((bg>>5)&63)*(256-a)+((fg>>5)&63)*a)>>8;
 unsigned b=((bg&31)*(256-a)+(fg&31)*a)>>8;
 return (uint16_t)((r<<11)|(g<<5)|b);
}
static unsigned glass_coverage(unsigned offset,unsigned x,unsigned y,int dashed)
{
 unsigned sum=0;
 for(unsigned k=0;k<4;k++) {
  unsigned index=offset+x*4+k;
  if(dashed && ((x*4+k)%40)>=24)continue;
  int center=stroke_center[index],half=stroke_lo[index];
  int low=center-half,high=center+half,top=(int)y*256,bottom=top+256;
  int a=low>top?low:top,b=high<bottom?high:bottom;
  if(b>a)sum+=(unsigned)(b-a);
 }
 return sum/4;
}
/* Inter grayscale labels retain the existing opaque field widths. */
static int glass_small(const RuntimeApi *api,int x,int y,const char *s,uint16_t tint,unsigned width)
{
 char line[50];unsigned n=0,cells=width?width/6:49;
 if(cells>49)cells=49;
 while(*s && n<cells)line[n++]=*s++;
 if(width)while(n<cells)line[n++]=' ';
 line[n]=0;
 return text(api,x,y,line,tint);
}
static void glass_status(const RuntimeApi *api)
{
 int second=glass_state==4;
 uint16_t tint=glass_frozen?RUNTIME_RGB565(255,190,72):0x77f5;
 (void)glass_small(api,79,7,second?(glass_frozen?"02 / HOLD":"02 / LIVE"):"01 / REFERENCE",second?tint:0xbdf7,140);
 const char *hint=glass_notice?glass_notice:glass_state==1?"Waiting for valid reference...":second?(glass_frozen?"HOLD / Click: resume / Double: restart":"LIVE / Click: hold / Double: restart"):"01  No glass / Click: next / Double: restart";
 (void)glass_small(api,12,160,hint,glass_notice?0xffe0:second?tint:0xbdf7,296);
}
static int glass_interrupted(const RuntimeApi *api)
{return api->should_stop() || (!painting_page && api->key_pressed && api->key_pressed());}
static void glass_render(const RuntimeApi *api)
{
 uint32_t started=api->millis?api->millis():0;
 glass_redraw=1;
 if(glass_interrupted(api))return;
 int second=glass_state==4,valid=glass_live_valid && !glass_notice;
 (void)ui_field(api,12,3,"GLASS",0xffff,16,60);
 glass_status(api);
 (void)glass_small(api,12,23,second?"- - REFERENCE   / GLASS":"LIVE SPECTRUM",0xbdf7,184);
 const char *labels[]={"VLT","IRR855","UVR","BLR","du'v'"};
 uint32_t scale=second?glass_scale():65536;
 uint64_t delta=0;
 if(second){int64_t a=glass_current.u-glass_reference.u,b=glass_current.v-glass_reference.v;
  uint64_t square=(uint64_t)(a*a+b*b);if(square){delta=square;uint64_t next=(delta+1)/2;while(next<delta){delta=next;next=(delta+glass_div(square,delta))/2;}}}
 /* Clear the metric panel when moving between the two stages. */
 RuntimeDisplayDraw clear={.op=DISPLAY_FILL_RECT,.x=204,.y=24,.data.rect={104,130}};
 if(glass_panel_stage!=second){(void)api->display_draw(&clear,sizeof(clear));glass_panel_stage=second;}
 if(second)for(unsigned i=0,row=0;i<5;i++) {
  if(i==2 && !runtime_has_uv(api))continue;
  (void)glass_small(api,204,34+row*24,labels[i],0xbdf7,0);
  int64_t value=0;int ok=valid;
  if(valid)switch(i) {
   case 0:value=glass_div(1000ULL*glass_current.lux,glass_reference.lux);break;
   case 1:ok=glass_reference.nir>0 && glass_current.nir>0;value=ok?1000-(int64_t)glass_div(1000*glass_current.nir,glass_reference.nir):0;break;
   case 2:ok=glass_reference.uv_valid && glass_current.uv_valid && glass_reference.uv>0 && glass_current.uv>0;value=ok?1000-(int64_t)glass_div(1000*glass_current.uv,glass_reference.uv):0;break;
   case 3:ok=glass_reference.blue>100;value=ok?1000-(int64_t)(glass_div(1000*glass_current.blue*scale,glass_reference.blue)>>16):0;break;
   default:value=delta;break;
  }
  glass_value(api,row++,value,ok,i==4);
 } else {
  (void)glass_small(api,208,32,"REFERENCE",0xbdf7,0);
  char b[20],*p=number(b,valid?glass_current.lux/1000:0);*p=0;
  (void)ui_field(api,208,48,valid?b:"--",0xffff,20,98);
  (void)glass_small(api,208,72,"lx",0xbdf7,0);
  (void)glass_small(api,208,96,"No glass",0xffff,0);
  (void)glass_small(api,208,110,"Keep light stable",0xbdf7,0);
  (void)glass_small(api,208,132,"Click to capture",0xffe0,0);
 }
 uint64_t peak=1;
 for(unsigned i=0;i<51;i++) {
  if(second && glass_reference.spd[i]>peak)peak=glass_reference.spd[i];
  uint64_t cur=(uint64_t)glass_current.spd[i]*scale>>16;
  if(valid && cur>peak)peak=cur;
 }
 for(unsigned x=0;x<188;x++)palette[x]=color(380+x*400/187);
 if(second)glass_geometry(&glass_reference,0,65536,peak);
 if(glass_interrupted(api))return;
 if(valid)glass_geometry(&glass_current,188*4,scale,peak);
 glass_geometry_ms=api->millis?api->millis()-started:0;
 if(glass_interrupted(api))return;
 RuntimeDisplayRegion region={.x=12,.y=35,.width=188,.height=112};
 if(api->display_stream_begin(&region,sizeof(region)))return;
 glass_transfer_ms=0;
 unsigned y=0;
 while(y<112) {
  if(glass_interrupted(api))break;
  RuntimeDisplayBuffer buffer;
  uint32_t transfer_start=api->millis?api->millis():0;
  if(api->display_stream_acquire(&buffer,sizeof(buffer)))break;
  glass_transfer_ms+=api->millis?api->millis()-transfer_start:0;
  unsigned rows=buffer.rows;if(rows>112-y)rows=112-y;
  if(!rows || buffer.stride<188 || buffer.count<rows*buffer.stride)break;
  for(unsigned row=0;row<rows;row++)for(unsigned x=0;x<188;x++) {
   unsigned yy=y+row;uint16_t bg=(yy==110 || yy==82 || yy==54 || yy==26)?0x18e3:0;
   unsigned slot=x*4;
   if(second && yy>=stroke_hi[slot] && yy<=stroke_hi[slot+1])bg=glass_blend(bg,0x9cf3,glass_coverage(0,x,yy,1));
   if(valid && yy>=stroke_hi[slot+2] && yy<=stroke_hi[slot+3])bg=glass_blend(bg,palette[x],glass_coverage(188*4,x,yy,0));
   buffer.pixels[row*buffer.stride+x]=bg;
  }
  transfer_start=api->millis?api->millis():0;
  if(api->display_stream_submit(buffer.token,rows))break;
  glass_transfer_ms+=api->millis?api->millis()-transfer_start:0;
  y+=rows;
 }
 uint32_t transfer_start=api->millis?api->millis():0;
 int ended=api->display_stream_end();
 glass_transfer_ms+=api->millis?api->millis()-transfer_start:0;
 if(y<112 || ended)return;
 (void)glass_small(api,12,148,"380",0x9cf3,0);
 (void)glass_small(api,66,148,"500",0x9cf3,0);
 (void)glass_small(api,133,148,"650",0x9cf3,0);
 (void)glass_small(api,171,148,"780nm",0x9cf3,0);
 glass_redraw=0;
 glass_frame_ms=api->millis?api->millis()-started:0;
 perf_frame(api,started,glass_geometry_ms,glass_frame_ms-glass_geometry_ms-glass_transfer_ms,glass_transfer_ms);
}
static void glass_clear(const RuntimeApi *api)
{
 glass_state=0;glass_frozen=0;glass_requested=0;glass_notice=0;glass_live_valid=0;
 glass_reference=(GlassSample){0};glass_current=(GlassSample){0};
 glass_poll_at=api->millis()-100U;glass_panel_stage=-1;glass_redraw=1;
}
static void glass_reset(const RuntimeApi *api)
{
 glass_clear(api);
 glass_render(api);
}
static void glass_click(const RuntimeApi *api)
{
 if(glass_state==1)return;
 if(glass_state==4){
  if(!glass_frozen && !glass_live_valid)return;
  glass_frozen=!glass_frozen;
  /* No graph transfer on HOLD: acknowledge the key immediately. */
  glass_status(api);return;
 }
 if(glass_live_valid && (uint32_t)(api->millis()-glass_current.stamp)<=2000) {
  glass_reference=glass_current;glass_state=4;glass_requested=glass_reference.stamp;
  glass_notice=0;glass_render(api);return;
 }
 glass_state=1;glass_requested=api->millis();glass_notice=0;
 glass_status(api);
}
static void glass_poll(const RuntimeApi *api)
{
 if(glass_frozen){if(glass_redraw)glass_render(api);return;}
 uint32_t now=api->millis();
 if((uint32_t)(now-glass_poll_at)<100)return;
 glass_poll_at=now;
 GlassSample next;
 if(glass_read(api,&next)) {
  if(glass_state==1){glass_reference=next;glass_current=next;glass_state=4;glass_requested=next.stamp;glass_live_valid=0;glass_render(api);return;}
  if(glass_state==4 && (next.model!=glass_reference.model || next.calibration!=glass_reference.calibration)) {
   glass_notice="Model changed / Click: new reference";glass_live_valid=0;glass_render(api);return;
  }
  if(glass_live_valid && glass_current.stamp==next.stamp){if(glass_redraw)glass_render(api);return;}
  glass_current=next;glass_live_valid=1;glass_notice=0;glass_render(api);
 } else if(glass_state==1 && (uint32_t)(now-glass_requested)>10000) {
  glass_state=0;glass_notice="No valid signal / Click: retry";glass_live_valid=0;glass_render(api);
 } else if(glass_live_valid && (uint32_t)(now-glass_current.stamp)>2000) {
  glass_live_valid=0;glass_notice="Waiting for valid signal...";glass_render(api);
 }
}
