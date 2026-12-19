#pragma once
/* IEC 62471:2006 Table 4.2, B(lambda) in ppm. The C09 model covers
 * 380..780 nm, so NEVER supply invented samples for 300..379 nm. */
_Static_assert(RUNTIME_SPECTRUM_POINTS==401,"Review blue screening wavelength grid");
static unsigned blue_weight(unsigned nm)
{
 /* 380..500 nm in 5 nm steps with linear interpolation. */
 static const uint32_t knots[]={
  10000,13000,25000,50000,100000,200000,400000,800000,900000,950000,
  980000,1000000,1000000,970000,940000,900000,800000,700000,620000,
  550000,450000,400000,220000,160000,100000
 };
 /* round(1e6 * 10^((450-nm)/50)), 500..599 nm, 1 nm steps. */
 static const uint32_t tail[]={
  100000,95499,91201,87096,83176,79433,75858,72444,69183,66069,
  63096,60256,57544,54954,52481,50119,47863,45709,43652,41687,
  39811,38019,36308,34674,33113,31623,30200,28840,27542,26303,
  25119,23988,22909,21878,20893,19953,19055,18197,17378,16596,
  15849,15136,14454,13804,13183,12589,12023,11482,10965,10471,
  10000,9550,9120,8710,8318,7943,7586,7244,6918,6607,
  6310,6026,5754,5495,5248,5012,4786,4571,4365,4169,
  3981,3802,3631,3467,3311,3162,3020,2884,2754,2630,
  2512,2399,2291,2188,2089,1995,1905,1820,1738,1660,
  1585,1514,1445,1380,1318,1259,1202,1148,1096,1047,
 };
 if(nm<380 || nm>700)return 0;
 if(nm>=600)return 1000;
 if(nm>=500)return tail[nm-500];
 unsigned i=(nm-380)/5,r=nm%5;
 return (knots[i]*(5-r)+knots[i+1]*r)/5;
}

/* Screen-only calibration, independent of board lux and channel factors.
 * Unity until independently calibrated. Minimum is a UI guard, not an EL. */
typedef struct {uint32_t gain_ppm,min_millilux;} BlueCalibration;
static const BlueCalibration blue_cal={1000000,1000};
static uint32_t blue_light_efficiency(const RuntimeSpectrum *s)
{
 uint64_t weighted=0,photopic=0;
 for(unsigned i=0;i<401;i++) {
  uint64_t v=s->values[i];
  photopic+=v*glass_photopic[i]*((i==0 || i==400)?1U:2U);
  if(i<=320)weighted+=v*blue_weight(380+i)*((i==0 || i==320)?1U:2U);
 }
 if(!photopic)return UINT32_MAX;
 /* Relative SPD normalized by its photopic integral. Split division keeps
  * full-scale 401-bin inputs in uint64_t. K_B,v unit = 1e-8 W/lm. */
 uint64_t den=photopic*683U,num=weighted*65535U;
 uint64_t whole=spectrum_div(num,den);
 uint64_t k=whole*100+spectrum_div((num-whole*den)*100+den/2,den);
 return k<UINT32_MAX?(uint32_t)k:UINT32_MAX;
}

enum BlueState {BLUE_OK,BLUE_LOW,BLUE_SAT,BLUE_COVERAGE,BLUE_INVALID,BLUE_RANGE};
enum BlueField {BLUE_H,BLUE_LUX,BLUE_ETH,BLUE_K,BLUE_E,BLUE_SHARE,BLUE_FIELDS};
typedef struct {uint32_t value[BLUE_FIELDS];enum BlueState state;} BlueScreen;
static BlueScreen blue_screen(const RuntimeSpectrum *s,const RuntimeSensorReading *c,
                              uint32_t now,BlueCalibration cal)
{
 BlueScreen out={.state=BLUE_INVALID};
 for(unsigned i=0;i<BLUE_FIELDS;i++)out.value[i]=UINT32_MAX;
 if(!s || now-s->timestamp_ms>2000U)return out;
 if((s->flags&RUNTIME_SENSOR_SATURATED) || s->status==RUNTIME_COLOR_CLIPPED) {
  out.state=BLUE_SAT;return out;
 }
 if(s->model_id!=RUNTIME_SPECTRUM_MODEL_ID){out.state=BLUE_COVERAGE;return out;}
 if(s->status==RUNTIME_COLOR_LOW){out.state=BLUE_LOW;return out;}
 if(!s->valid || !s->calibration_id || !c || c->sensor!=RUNTIME_SENSOR_COLOR ||
    c->timestamp_ms!=s->timestamp_ms || c->count<13 || c->values[12]!=s->calibration_id)return out;
 if(c->flags&RUNTIME_SENSOR_SATURATED){out.state=BLUE_SAT;return out;}
 uint32_t lux=c->values[11];
 if(lux==UINT32_MAX)return out;
 out.value[BLUE_LUX]=lux;
 if(!lux || lux<cal.min_millilux){out.state=BLUE_LOW;return out;}
 uint32_t raw=blue_light_efficiency(s);
 if(raw==UINT32_MAX || !cal.gain_ppm)return out;
 uint64_t k=spectrum_div((uint64_t)raw*cal.gain_ppm+500000,1000000);
 if(!k || k>=UINT32_MAX){out.state=BLUE_RANGE;return out;}
 /* Small-source 100 s reference ONLY: Eref=1 W/m². K=EB/Ev is
  * computed before the absolute scaling to avoid dividing rounded EB.
  * Ethr in 0.1 lx; H in 0.01 percent. Neither uses rounded Ethr. */
 uint64_t product=k*lux;
 uint64_t eb=spectrum_div(product+50000,100000);
 uint64_t eth=spectrum_div(1000000000U+k/2,k);
 if(!eth || !eb || eb>=UINT32_MAX){out.state=BLUE_RANGE;return out;}
 out.value[BLUE_K]=(uint32_t)k;
 out.value[BLUE_E]=(uint32_t)eb;
 out.value[BLUE_ETH]=(uint32_t)eth;
 out.value[BLUE_H]=(uint32_t)spectrum_div(product+5000000,10000000);
 out.value[BLUE_SHARE]=spectrum_blue_ratio(s);
 out.state=BLUE_OK;
 return out;
}

#define BLUE_ACCENT 0x55ff
static int blue_details;
static BlueScreen blue_current;
static void blue_light_layout(const RuntimeApi *api)
{
 const uint16_t muted=0x9cf3;
 (void)ui_field(api,14,5,"蓝光筛查",0xffff,12,98);
 (void)ui_field(api,114,5,"380-700 nm 估计",muted,12,114);


 (void)ui_field(api,146,81,"380",muted,10,32);
 (void)ui_center_field(api,194,81,"500",BLUE_ACCENT,10,32);
 (void)ui_field_aligned(api,238,81,"780 nm",muted,10,68,2);
 if(!blue_details) {
  (void)ui_field(api,14,79,"自定义筛查分档",muted,12,124);
  (void)ui_field(api,14,149,"小光源 100 s 参考",muted,12,167);
  (void)ui_field_aligned(api,183,149,"双击看数据",BLUE_ACCENT,12,123,2);
  return;
 }
 (void)ui_field(api,14,80,"400-500 nm",muted,10,65);
 (void)ui_field(api,14,25,"H 小光源 100 s",muted,12,130);
 (void)ui_field(api,14,95,"照度",BLUE_ACCENT,12,105);
 (void)ui_field_aligned(api,119,95,"lx",muted,10,31,2);
 (void)ui_field(api,170,95,"Ethr 参考",BLUE_ACCENT,12,108);
 (void)ui_field_aligned(api,278,95,"lx",muted,10,28,2);
 (void)ui_field(api,14,131,"K_B,v",BLUE_ACCENT,12,65);
 (void)ui_field_aligned(api,79,131,"W/lm",muted,10,71,2);
 (void)ui_field(api,170,131,"E_B",BLUE_ACCENT,12,65);
 (void)ui_field_aligned(api,235,131,"W/m2",muted,10,71,2);
}

enum {BLUE_W=160,BLUE_PLOT_H=54};
typedef struct {uint16_t height[BLUE_W],ink[BLUE_W];int valid;} BluePlot;
static void blue_plot_row(uint16_t *pixels,unsigned y,const void *data)
{
 const BluePlot *plot=data;
 for(unsigned x=0;x<BLUE_W;x++) {
  int blue=x>=8 && x<=48;
  uint16_t ink=plot->ink[x];
  uint16_t bg=blue?0x0928:0x0842;
  if(y==13 || y==26 || y==39)bg=blue?0x11cc:0x10a4;
  if(x==8 || x==48)bg=0x2372;
  if(y>=51)bg=ink;
  else if(plot->valid) {
   int edge=plot->height[x],prior=plot->height[x?x-1:x];
   int top=edge<prior?edge:prior,bottom=edge>prior?edge:prior;
   int py=(int)y*16;
   if(py>=edge)bg=blend(bg,ink,(blue?212:128)-y*2);
   int distance=py<top?top-py:py>bottom?py-bottom:0;
   if(distance<20)bg=blend(bg,blue?0x87ff:blend(ink,0xffff,118),256-distance*12);
  }
  pixels[x]=bg;
 }
}
static int blue_plot(const RuntimeApi *api,const RuntimeSpectrum *s)
{
 BluePlot plot={.valid=s!=0};
 unsigned peak=1;
 for(unsigned x=0;x<BLUE_W;x++) {
  unsigned lo=x*401/BLUE_W,hi=(x+1)*401/BLUE_W;
  /* Peak pooling preserves narrow emission lines in the reduced plot. */
  unsigned v=0;
  if(s)for(unsigned i=lo;i<hi;i++)if(s->values[i]>v)v=s->values[i];
  plot.height[x]=v;
  if(v>peak)peak=v;
  plot.ink[x]=color(380+lo);
 }
 for(unsigned x=0;x<BLUE_W;x++)plot.height[x]=49*16-plot.height[x]*46U*16/peak;
 return ui_plot(api,146,24,BLUE_W,BLUE_PLOT_H,blue_plot_row,&plot);
}
/* Custom reference bands, not IEC hazard classes. Use the unrounded
 * product (K in 1e-8 W/lm times millilux) at each boundary. */
static const uint16_t blue_inks[]={0x36b0,0x9e8b,0xfec5,0xfc48,0xfaeb};
static const char *const blue_names[]={"很低","较低","中等","较高","达到或超过参考值"};
static const char *const blue_messages[]={"--","低照度","已饱和","光谱不足","无数据","超出范围"};
static unsigned blue_position(const BlueScreen *s)
{
 if(s->state!=BLUE_OK)return UINT32_MAX;
 static const uint64_t limits[]={0,10000000000ULL,30000000000ULL,60000000000ULL,100000000000ULL};
 uint64_t product=(uint64_t)s->value[BLUE_K]*s->value[BLUE_LUX];
 unsigned band=0;
 while(band<4 && product>=limits[band+1])band++;
 uint64_t span=band==4?product:limits[band+1]-limits[band];
 return 58*band+6+(unsigned)spectrum_div((product-limits[band])*44,span);
}
static void blue_slider_row(uint16_t *pixels,unsigned y,const void *data)
{
 unsigned mark=*(const unsigned *)data;
 for(unsigned x=0;x<290;x++) {
  unsigned band=x/58,local=x%58;
  unsigned edge=local<29?local:57-local;
  unsigned row=y<14?y:27-y;
  uint16_t ink=0;
  if(row>=7 && edge>=1 && (row>=9 || edge>=10-row)) {
   ink=mark==UINT32_MAX?0x2145:blue_inks[band];
   if(mark!=UINT32_MAX && band!=mark/58)ink=blend(0,ink,175);
  }
  if(mark!=UINT32_MAX) {
   unsigned d=x>mark?x-mark:mark-x;
   if(d<=3)ink=0;
   if(d<=1 || (row<5 && d<=5-row))ink=0xffff;
  }
  pixels[x]=ink;
 }
}
static int blue_slider(const RuntimeApi *api,const BlueScreen *s,int force)
{
 static unsigned previous=UINT32_MAX;
 static enum BlueState state=BLUE_INVALID;
 unsigned pos=blue_position(s),band=pos/58;
 if(!force && pos==previous && state==s->state)return 0;
 if(force || previous/58!=band || state!=s->state) {
  char code[]="L1";
  int ok=s->state==BLUE_OK;
  uint16_t ink=ok?blue_inks[band]:0x9cf3;
  if(ok)code[1]+=(char)band;
  if(ui_field(api,14,26,ok?code:"--",ink,32,120) ||
     ui_field(api,14,63,ok?blue_names[band]:blue_messages[s->state],ink,12,128))return DISPLAY_ERROR;
  for(unsigned i=0;i<5;i++) {
   code[1]=(char)('1'+i);
   if(ui_center_field(api,44+58*i,124,code,i==band?ink:0x9cf3,12,54))return DISPLAY_ERROR;
  }
 }
 if(ui_plot(api,15,95,290,28,blue_slider_row,&pos))return DISPLAY_ERROR;
 previous=pos;state=s->state;
 return 0;
}

/* Linear 0..200% reference scale, no risk colors or safety judgement. */
static int blue_reference_bar(const RuntimeApi *api,uint32_t h)
{
 uint16_t pixels[124*8];
 unsigned mark=h>=20000?122:2+(h*120+10000)/20000;
 for(unsigned y=0;y<8;y++)for(unsigned x=0;x<124;x++) {
  int valid=h!=UINT32_MAX;
  uint16_t ink=y>=2 && y<6?(valid && x<mark?0x2478:0x1126):0;
  if(valid && x==62)ink=0xff13;
  if(valid && x+1>=mark && x<=mark+1)ink=0xffff;
  pixels[y*124+x]=ink;
 }
 RuntimeDisplayDraw d={.op=DISPLAY_BITMAP,.x=14,.y=70,
  .data.bitmap={.pixels=pixels,.count=992,.width=124,.height=8,.stride=124}};
 return api->display_draw(&d,sizeof(d));
}
static int blue_value(const RuntimeApi *api,unsigned field,uint32_t v,enum BlueState state)
{
 static const unsigned xs[]={12,14,170,14,170,79},ys[]={38,108,108,144,144,79};
 static const unsigned digits[]={2,3,1,8,6,1};

 char label[20]="--";
 const char *shown=label;
 uint32_t original=v;
 unsigned size=field==BLUE_H?32:field==BLUE_SHARE?12:20;
 unsigned width=field==BLUE_H?130:field==BLUE_SHARE?59:136;
 if(v==UINT32_MAX) {
  if(field==BLUE_H){shown=blue_messages[state];size=12;}
 } else {
  unsigned decimals=digits[field];
  if(field==BLUE_H) {
   if(v>=99995){v=(v+50)/100;decimals=0;size=20;}
   else if(v>=10000){v=(v+5)/10;decimals=1;}
   if(!v){shown="<0.01%";size=20;}
  }
  if(field==BLUE_LUX && v>=100000){v=(v/10+5)/10;decimals=1;}
  if(field==BLUE_K && v>=1000000000U)size=16;
  char *p=quality_fixed(label,v,decimals);
  if(field==BLUE_H || field==BLUE_SHARE){*p++='%';*p=0;}
 }
 uint16_t ink=v==UINT32_MAX?0x9cf3:field==BLUE_H || field==BLUE_SHARE?BLUE_ACCENT:0xffff;
 if(field==BLUE_H) {
  /* Erase the entire old large-number area when switching font size. */
  int e=ui_aa_field_height(api,12,38,ui_translate(shown),ink,size,130,0,0,32);
  return e?e:blue_reference_bar(api,original);
 }
 return ui_aa_field_height(api,xs[field],ys[field],shown,ink,size,width,field==BLUE_SHARE?2:0,0,field==BLUE_SHARE?12:20);
}
static void blue_render(const RuntimeApi *api,int force)
{
 static BlueScreen painted;
 if(!blue_details){blue_slider(api,&blue_current,force);return;}
 for(unsigned i=0;i<BLUE_FIELDS;i++) {
  if(!force && painted.value[i]==blue_current.value[i] && (i || painted.state==blue_current.state))continue;
  if(!blue_value(api,i,blue_current.value[i],blue_current.state)) {
   painted.value[i]=blue_current.value[i];
   if(!i)painted.state=blue_current.state;
  }
 }
}
static void blue_clear_row(uint16_t *pixels,unsigned y,const void *data)
{
 (void)y;
 for(unsigned x=0;x<*(const unsigned *)data;x++)pixels[x]=0;
}
static void blue_toggle_details(const RuntimeApi *api)
{
 static const unsigned upper=134,lower=300;
 blue_details=!blue_details;
 (void)ui_plot(api,10,24,upper,69,blue_clear_row,&upper);
 (void)ui_plot(api,10,93,lower,73,blue_clear_row,&lower);
 blue_light_layout(api);
 blue_render(api,1);
}
static void blue_light_poll(const RuntimeApi *api,int force)
{
 static uint32_t polled_at,plotted_at,last_frame;
 static int has_plot;
 uint32_t now=api->millis();
 if(!force && now-polled_at<100)return;
 polled_at=now;
 RuntimeSpectrum spectrum;
 RuntimeSensorReading color_frame;
 int status=api->spectrum_cached(&spectrum,sizeof(spectrum));
 if(status==RUNTIME_SENSOR_BUSY && !force && now-last_frame<=2000U)return;
 int ce=status?RUNTIME_SENSOR_UNAVAILABLE:
  api->sensor_cached(RUNTIME_SENSOR_COLOR,&color_frame,sizeof(color_frame));
 BlueScreen next=blue_screen(status?0:&spectrum,ce?0:&color_frame,now,blue_cal);
 int valid=next.state==BLUE_OK;
 if(valid)last_frame=spectrum.timestamp_ms;
 if(force || valid!=has_plot || (valid && spectrum.timestamp_ms!=plotted_at)) {
  if(!blue_plot(api,valid?&spectrum:0)) {
   has_plot=valid;
   plotted_at=valid?spectrum.timestamp_ms:0;
  }
 }
 blue_current=next;
 blue_render(api,force);
}
