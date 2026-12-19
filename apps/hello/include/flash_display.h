#pragma once
/* Result-first layout for the 320 x 172 display. All changing fields are opaque. */
static RuntimeFlashReading flash_reading;
static uint32_t flash_painted;
static unsigned flash_command=FLASH_START;
#define FLASH_INK 0xffff
#define FLASH_MUTED 0x8c71
#define FLASH_ACCENT 0x6f36
static const char *flash_copy(const char *zh,const char *en)
{return ui_language?en:zh;}
static const char *flash_outcome(uint32_t flags)
{
 switch(flags&FLASH_OUTCOME_MASK) {
 case FLASH_OUTCOME_ACCEPTED:
  return flash_copy("色度计算失败","Color unavailable");
 case FLASH_OUTCOME_SATURATED:
  switch(flags&(FLASH_SAT_ANALOG|FLASH_SAT_DIGITAL)) {
  case FLASH_SAT_ANALOG:
   return flags&FLASH_SAT_THRESHOLD?flash_copy("模拟饱和+软件","Analog + software"):flash_copy("模拟饱和","Analog saturation");
  case FLASH_SAT_DIGITAL:
   return flags&FLASH_SAT_THRESHOLD?flash_copy("数字饱和+软件","Digital + software"):flash_copy("数字饱和","Digital saturation");
  case FLASH_SAT_ANALOG|FLASH_SAT_DIGITAL:
   return flags&FLASH_SAT_THRESHOLD?flash_copy("模拟+数字+软件","Analog+digital+SW"):flash_copy("模拟及数字饱和","Analog + digital");
  }
  switch(flags&(FLASH_SAT_CHIP|FLASH_SAT_THRESHOLD)) {
  case FLASH_SAT_CHIP: return flash_copy("芯片饱和","Chip saturation");
  case FLASH_SAT_THRESHOLD: return flash_copy("超过软件阈值","Software limit");
  case FLASH_SAT_CHIP|FLASH_SAT_THRESHOLD: return flash_copy("芯片及软件饱和","Chip + software");
  default: return flash_copy("传感器饱和","Sensor saturated");
  }
 case FLASH_OUTCOME_WEAK: return flash_copy("闪光信号太弱","Flash too weak");
 case FLASH_OUTCOME_LONG: return flash_copy("亮光持续过久","Light stayed on");
 case FLASH_OUTCOME_GAP: return flash_copy("采样中断","Sampling gap");
 case FLASH_OUTCOME_ENERGY: return flash_copy("闪光能量不一致","Exposure differs");
 case FLASH_OUTCOME_COLOR: return flash_copy("闪光颜色不一致","Flash color differs");
 case FLASH_OUTCOME_STOPPED: return flash_copy("测量已停止","Stopped mid-flash");
 default: return "";
 }
}
static void flash_label(const RuntimeApi *api,int x,int y,const char *s,unsigned width)
{(void)ui_field(api,x,y,s,FLASH_MUTED,12,width);}
static void flash_number(const RuntimeApi *api,int x,int y,uint32_t value,unsigned decimals,int available,unsigned size,unsigned width,uint16_t ink)
{
 char b[24];
 if(available)quality_fixed(b,value,decimals);
 else {b[0]='-';b[1]='-';b[2]=0;}
 (void)ui_field(api,x,y,b,ink,size,width);
}
static void flash_stat(const RuntimeApi *api,int x,const char *label,uint32_t value,int gain,uint16_t ink)
{
 flash_label(api,x,118,label,64);
 char b[24],*p=b;
 if(gain){p=quality_fixed(p,value/100,1);*p++='x';*p=0;}
 else if(value>=100000){p=quality_fixed(p,value/100,1);*p++='k';*p=0;}
 else *number(p,value)=0;
 (void)ui_field(api,x,132,b,ink,16,64);
}
/* Display history is the published aggregate, never a raw pulse waveform. */
enum { FLASH_HISTORY=14 };
static uint32_t exposure_history[FLASH_HISTORY];
static unsigned exposure_count;
static void flash_graph_row(uint16_t *pixels,unsigned y,const void *data)
{
 const unsigned *heights=data;
 for(unsigned i=0;i<FLASH_HISTORY;i++)for(unsigned j=0;j<10;j++) {
  uint16_t ink=i==FLASH_HISTORY-1?FLASH_ACCENT:0x3491;
  pixels[i*10+j]=j>=8?0:y+heights[i]>=16?ink:y==15?0x39e7:0x0882;
 }
}
static void flash_temperature_row(uint16_t *pixels,unsigned y,const void *data)
{
 /* Approximate warm-to-cool key, 2000 K to 10000 K in 2000 K steps. */
 static const uint16_t stops[]={0xfa42,0xfd8d,0xff9b,0xb6ff,0x543f};
 unsigned mark=*(const unsigned *)data;
 for(unsigned x=0;x<136;x++) {
  unsigned k=x/34;
  uint16_t ink=blend(stops[k],stops[k+1],(x%34)*256/34);
  unsigned d=x>mark?x-mark:mark-x;
  pixels[x]=d<=1?0xffff:d==2?0:y>=5 && y<13?ink:0;
 }
}
static void flash_graphs(const RuntimeApi *api,const RuntimeFlashReading *r,int append)
{
 int ok=(r->flags&FLASH_RESULT_VALID)!=0;
 unsigned kelvin=r->cct<2000?2000:r->cct>10000?10000:r->cct;
 unsigned mark=ok?2+(kelvin-2000)*131/8000:200;
 (void)ui_plot(api,14,74,136,16,flash_temperature_row,&mark);
 if(ok && append) {
  for(unsigned i=1;i<FLASH_HISTORY;i++)exposure_history[i-1]=exposure_history[i];
  exposure_history[FLASH_HISTORY-1]=r->millilux_seconds;
  if(exposure_count<FLASH_HISTORY)exposure_count++;
 }
 unsigned heights[FLASH_HISTORY]={0};
 if(ok) {
  uint32_t peak=1;
  for(unsigned i=FLASH_HISTORY-exposure_count;i<FLASH_HISTORY;i++)
   if(exposure_history[i]>peak)peak=exposure_history[i];
  for(unsigned i=FLASH_HISTORY-exposure_count;i<FLASH_HISTORY;i++)
   heights[i]=(unsigned)spectrum_div((uint64_t)exposure_history[i]*16+peak/2,peak);
 }
 (void)ui_plot(api,168,74,140,16,flash_graph_row,heights);
}
static void flash_selection(const RuntimeApi *api,const RuntimeFlashReading *r)
{
 /* The unfinished part of a trigger stays neutral until classification. */
 unsigned good=0,done=0;
 if(r->detected) {
  good=(unsigned)spectrum_div((uint64_t)r->valid*292,r->detected);
  done=(unsigned)spectrum_div(((uint64_t)r->valid+r->invalid)*292,r->detected);
 }
 uint16_t pixels[292*3];
 for(unsigned x=0;x<292;x++)
  pixels[x]=pixels[x+292]=pixels[x+584]=x<good?FLASH_ACCENT:x<done?0xfbaa:0x2124;
 RuntimeDisplayDraw d={.op=DISPLAY_BITMAP,.x=14,.y=111,
  .data.bitmap={.pixels=pixels,.count=876,.width=292,.height=3,.stride=292}};
 (void)api->display_draw(&d,sizeof(d));
}
static void flash_render(const RuntimeApi *api,int force)
{
 RuntimeFlashReading next;
 int error=api->flash_control(flash_command,0,0,&next,sizeof(next));
 if(error)return;
 /* A busy START/RESET is retried on the next tick. Repaint the full
  * page then, even if the new session reused a revision number. */
 int reset=flash_command==FLASH_RESET;
 if(reset)exposure_count=0;
 force|=flash_command!=FLASH_READ;
 flash_command=FLASH_READ;
 if(!force && next.revision==flash_painted) {
  flash_reading.timestamp_ms=next.timestamp_ms;
  return;
 }
 RuntimeFlashReading prev=flash_reading;
 flash_reading=next;flash_painted=next.revision;
 int ok=(next.flags&FLASH_RESULT_VALID)!=0;
 int changed=((next.flags^prev.flags)&FLASH_RESULT_VALID) ||
  next.cct!=prev.cct || next.millilux_seconds!=prev.millilux_seconds ||
  next.duv_micro!=prev.duv_micro || next.x_micro!=prev.x_micro || next.y_micro!=prev.y_micro;
 int running=(next.flags&FLASH_RUNNING)!=0;
 int converged=(next.flags&FLASH_CONVERGED)!=0;
 char b[32],*p=b;const char *label;
 if(force) {
  (void)ui_field(api,14,6,flash_copy("闪光测量","Flash meter"),FLASH_INK,12,84);
  (void)ui_field(api,102,7,flash_copy("估计","EST"),FLASH_MUTED,12,40);
 }
 if(force || ((next.flags^prev.flags)&(FLASH_RUNNING|FLASH_BASELINE_READY|FLASH_CONVERGED|FLASH_FAULT|FLASH_RECOVERING))) {
  /* The radio strip also paints black pixels when both radios are off. */
  enum {PILL_W=80,PILL_X=STATUS_RADIO_LEFT_X-6-PILL_W};
  const char *state=next.flags&FLASH_FAULT?flash_copy("采样异常","Error"):
   !running?flash_copy("已停止","Stopped"):
   next.flags&FLASH_RECOVERING?flash_copy("恢复中","Recovering"):
   !(next.flags&FLASH_BASELINE_READY)?flash_copy("准备中","Preparing"):
   converged?flash_copy("已收敛","Converged"):
   flash_copy("等待闪光","Ready");
  uint16_t accent=next.flags&FLASH_FAULT?0xfaaa:(converged && running)?FLASH_ACCENT:FLASH_MUTED;
  uint16_t pill=next.flags&FLASH_FAULT?0x3003:(converged && running)?0x0924:0x18c3;
  (void)quality_box(api,PILL_X,3,PILL_W,21,pill,1,0);
  (void)ui_aa_field_height(api,PILL_X+4,7,state,accent,12,PILL_W-8,1,pill,12);
 }
 if(force) {
  flash_label(api,14,27,flash_copy("色温","Color temp."),120);
  flash_label(api,170,27,flash_copy("积分照度","Exposure"),88);
  (void)ui_field_aligned(api,256,28,"lx.s",FLASH_MUTED,10,50,2);
  (void)ui_field_aligned(api,132,28,"K",FLASH_MUTED,10,20,2);
 }
 int result_changed=force || changed;
 if(result_changed) {
  flash_number(api,12,40,next.cct,0,ok,32,126,ok?FLASH_INK:FLASH_MUTED);
  /* Two decimal places keep the exposure legible without implying precision. */
  unsigned decimals=next.millilux_seconds>=10000000U?0:next.millilux_seconds>=1000000U?1:2;
  uint32_t rounded=next.millilux_seconds;
  if(decimals==2)rounded=(rounded+5)/10;
  else if(decimals==1)rounded=(rounded+50)/100;
  else rounded=rounded/1000+(rounded%1000>=500);
  flash_number(api,168,40,rounded,decimals,ok,32,140,ok?FLASH_INK:FLASH_MUTED);
  flash_graphs(api,&next,reset || changed || !exposure_count);
  label="Duv ";while(*label)*p++=*label++;
  if(ok){if(next.duv_micro<0)*p++='-';quality_fixed(p,(uint32_t)(next.duv_micro<0?-next.duv_micro:next.duv_micro)/100,4);}
  else {*p++='-';*p++='-';*p=0;}
  (void)ui_field(api,14,94,b,0xbdf7,12,100);
  p=b;*p++='x';*p++=' ';if(ok)quality_fixed(p,next.x_micro/100,4);else {*p++='-';*p++='-';*p=0;}
  (void)ui_field(api,124,94,b,0xbdf7,12,86);
  p=b;*p++='y';*p++=' ';if(ok)quality_fixed(p,next.y_micro/100,4);else {*p++='-';*p++='-';*p=0;}
  (void)ui_field(api,224,94,b,0xbdf7,12,82);
 }
 if(force || next.detected!=prev.detected || next.valid!=prev.valid || next.invalid!=prev.invalid)
  flash_selection(api,&next);
 if(force || next.detected!=prev.detected)flash_stat(api,14,flash_copy("检测","Flashes"),next.detected,0,FLASH_INK);
 if(force || next.valid!=prev.valid)flash_stat(api,89,flash_copy("有效","Valid"),next.valid,0,FLASH_ACCENT);
 if(force || next.invalid!=prev.invalid)flash_stat(api,165,flash_copy("无效","Rejected"),next.invalid,0,0xfbaa);
 if(force || next.gain_milli!=prev.gain_milli)flash_stat(api,242,flash_copy("增益","Gain"),next.gain_milli,1,FLASH_INK);
 if(force || next.deviation_ppm!=prev.deviation_ppm ||
    ((next.flags^prev.flags)&(FLASH_CONVERGED|FLASH_OUTCOME_MASK|FLASH_RESULT_VALID|FLASH_SAT_MASK))) {
  uint32_t outcome=next.flags&FLASH_OUTCOME_MASK;
  if(outcome && (outcome!=FLASH_OUTCOME_ACCEPTED || !ok)) {
   (void)ui_field(api,14,155,flash_outcome(next.flags),0xfbaa,12,130);
  } else {
   p=b;label=flash_copy("偏差 ","Spread ");while(*label)*p++=*label++;
   if(next.deviation_ppm!=UINT32_MAX){p=quality_fixed(p,next.deviation_ppm/100,2);*p++='%';*p=0;}
   else {*p++='-';*p++='-';*p=0;}
   (void)ui_field(api,14,155,b,converged?FLASH_ACCENT:FLASH_MUTED,12,130);
  }
 }
 if(force || ((next.flags^prev.flags)&FLASH_RUNNING))
  (void)ui_field_aligned(api,146,155,running?flash_copy("短按停止 / 双击清零","Click: stop / 2x: reset"):
  flash_copy("短按继续 / 双击清零","Click: resume / 2x: reset"),FLASH_MUTED,10,160,2);
}
