#pragma once

enum { IR_ACCENT=0xfc72, IR_LABEL=0xfe79, IR_GRID=0x792a, IR_PLOT_BG=0x2804 };

static uint32_t ir_opened,ir_painted_at;
static unsigned ir_plot_scale;
enum { IR_PLOT_W=296, IR_PLOT_H=66, IR_PLOT_MIN_SCALE=4, IR_STATUS_X=122 };

static void ir_status_field(const RuntimeApi *api,const char *status,uint16_t color)
{
 (void)ui_field(api,IR_STATUS_X,6,status,color,12,STATUS_RADIO_LEFT_X-IR_STATUS_X-8);
}

static void ir_plot(const RuntimeApi *api,const RuntimeIrReading *reading)
{
 uint8_t heights[IR_PLOT_W];
 unsigned count=reading->count<=IR_HISTORY?reading->count:0;
 unsigned peak=0;
 for(unsigned i=0;i<count;i++)
  if(reading->history[i]>peak)peak=reading->history[i];
 unsigned target=peak+(peak+3)/4;
 if(target<IR_PLOT_MIN_SCALE)target=IR_PLOT_MIN_SCALE;
 /* Expand immediately. Relax gradually when a large pulse scrolls out. */
 if(!count || target>=ir_plot_scale)ir_plot_scale=target;
 else ir_plot_scale-=(ir_plot_scale-target+3)/4;
 char range[16]="0-";
 *number(range+2,ir_plot_scale)=0;
 (void)ui_field(api,160,44,range,IR_LABEL,12,84);
 for(unsigned x=0;x<IR_PLOT_W;x++) {
  unsigned slot=x*IR_HISTORY/IR_PLOT_W;
  unsigned missing=IR_HISTORY-count;
  if(slot<missing){heights[x]=IR_PLOT_H;continue;}
  unsigned v=reading->history[slot-missing];
  heights[x]=(uint8_t)(IR_PLOT_H-1-v*(IR_PLOT_H-1)/ir_plot_scale);
 }
 RuntimeDisplayRegion region={.x=12,.y=64,.width=IR_PLOT_W,.height=IR_PLOT_H};
 if(api->display_stream_begin(&region,sizeof(region)))return;
 for(unsigned y=0;y<IR_PLOT_H && !api->should_stop();) {
  RuntimeDisplayBuffer b;
  if(api->display_stream_acquire(&b,sizeof(b)))break;
  unsigned rows=IR_PLOT_H-y;
  if(rows>b.rows)rows=b.rows;
  uint16_t *pixels=b.pixels;
  for(unsigned row=0;row<rows;row++)for(unsigned x=0;x<IR_PLOT_W;x++) {
   unsigned py=y+row,a=heights[x?x-1:x],z=heights[x];
   unsigned top=a<z?a:z,bottom=a<z?z:a;
   uint16_t color=(py%((IR_PLOT_H-1)/3)==0 && x%8<4)?IR_GRID:IR_PLOT_BG;
   if(a<IR_PLOT_H && z<IR_PLOT_H && py>=top && py<=bottom+1)color=IR_ACCENT;
   pixels[row*b.stride+x]=color;
  }
  if(api->display_stream_submit(b.token,rows))break;
  y+=rows;
 }
 (void)api->display_stream_end();
}

static void ir_number(const RuntimeApi *api,int x,int y,unsigned size,unsigned width,
                      unsigned value,int valid,uint16_t color)
{
 char label[12]="--";
 if(valid)*number(label,value)=0;
 (void)ui_field(api,x,y,label,color,size,width);
}

static void ir_render(const RuntimeApi *api,int initial)
{
 uint32_t now=api->millis();
 if(!initial && (held || now-ir_painted_at<90U || (api->key_pressed && api->key_pressed())))return;
 RuntimeIrReading r={0};
 int e=initial?RUNTIME_SENSOR_UNAVAILABLE:api->ir_cached(&r,sizeof(r));
 if(e==RUNTIME_SENSOR_BUSY)return;
 if(e || (int32_t)(r.timestamp_ms-ir_opened)<=0 || (int32_t)(now-r.timestamp_ms)>250)r=(RuntimeIrReading){0};
 ir_painted_at=now;
 int valid=(r.flags&IR_READY)!=0;
 const char *status=r.flags&IR_CLIPPED?(ui_language?"SATURATED":"饱和"):
  r.flags&IR_DETECTED?(ui_language?"IR DETECTED":"检测到红外"):
  valid?(ui_language?"LISTENING":"等待信号"):
  e<0 && e!=RUNTIME_SENSOR_UNAVAILABLE?(ui_language?"READ ERROR":"读取失败"):
  (ui_language?"SETTLING":"正在采样");
 ir_status_field(api,status,r.flags&IR_CLIPPED?0xffe0:r.flags&IR_DETECTED?IR_ACCENT:IR_LABEL);
 ir_number(api,12,36,24,74,r.strength,valid,IR_ACCENT);
 ir_number(api,78,135,12,62,r.peak,valid,0xffff);
 ir_number(api,225,135,12,82,r.background,valid,0xffff);
 if(r.gain_milli==500)(void)ui_field(api,225,153,"0.5",0xffff,12,53);
 else ir_number(api,225,153,12,53,r.gain_milli/1000,r.gain_milli!=0,0xffff);
 ir_plot(api,&r);
}

static void ir_layout(const RuntimeApi *api)
{
 ir_opened=api->millis();
 ir_plot_scale=IR_PLOT_MIN_SCALE;
 (void)ui_field(api,12,4,"IR TEST",IR_ACCENT,16,100);
 (void)ui_field(api,12,23,ui_language?"Relative IR":"红外相对强度",IR_LABEL,12,148);
 (void)ui_field(api,88,44,"counts",IR_LABEL,12,58);
 (void)ui_field(api,12,135,ui_language?"Peak":"峰值",IR_LABEL,12,66);
 (void)ui_field(api,157,135,ui_language?"Background":"背景",IR_LABEL,12,68);
 (void)ui_field(api,12,153,ui_language?"Integration":"积分",IR_LABEL,12,66);
 (void)ui_field(api,78,153,"2 ms",0xffff,12,62);
 (void)ui_field(api,157,153,ui_language?"Gain":"增益",IR_LABEL,12,68);
 (void)ui_field(api,278,153,"x",IR_LABEL,12,16);
 (void)ui_field(api,249,44,"128 ms",IR_LABEL,12,58);
 ir_render(api,1);
}
