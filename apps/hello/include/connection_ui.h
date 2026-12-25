#pragma once
#include "runtime_api.h"
#include "display_layout.h"
#include "app_preferences.h"
#include "status_battery.h"
#include "status_icons.h"
#include "ui_connection_text.h"
static inline void connection_rect(const RuntimeApi *a,int x,int y,unsigned w,unsigned h,uint16_t c)
{
 RuntimeDisplayDraw d={.op=DISPLAY_FILL_RECT,.x=x,.y=y,.color=c,.data.rect={w,h}};
 if(a->display_draw)(void)a->display_draw(&d,sizeof(d));
}
static inline void connection_text(const RuntimeApi *a,int x,int y,const char *s,unsigned scale,uint16_t c)
{
 uint16_t background=y==28?(c==0x6eff?0x2126:0x1082):y>=51 && y<143?0x0841:0;
 (void)ui_connection_draw(a,x,y,s,scale,c,background);
}
static inline void connection_tabs(const RuntimeApi *a,int selected)
{
 connection_text(a,12,6,"CONNECTION",1,0x9cf3);
 connection_rect(a,12,24,296,17,0x1082);
 int x=selected==0?12:selected==1?112:232;
 unsigned w=selected==0?96:selected==1?116:76;
 connection_rect(a,x,24,w,17,0x2126);
 connection_text(a,44,28,"Wi-Fi",1,selected==0?0x6eff:0x7bef);
 connection_text(a,146,28,"Bluetooth",1,selected==1?0x6eff:0x7bef);
 connection_text(a,270,28,"HA ",1,selected==2?0x6eff:0x7bef);
 (void)status_icon_on(a,22,24,status_wifi_16,16,selected==0?STATUS_LINKED:0x7bef,selected==0?0x2126:0x1082);
 (void)status_icon_on(a,122,24,status_bluetooth_16,16,selected==1?STATUS_LINKED:0x7bef,selected==1?0x2126:0x1082);
 (void)status_icon_on(a,242,24,status_house_16,16,selected==2?STATUS_LINKED:0x7bef,selected==2?0x2126:0x1082);
 connection_rect(a,x,40,w,2,0x6eff);
 connection_rect(a,12,153,296,1,0x2104);
 connection_text(a,12,159,"Click: switch tab   Hold: next",1,0x9cf3);
}
/* Connection pages have no sensor paint loop. Read power once per UI refresh. */
static inline void connection_battery(const RuntimeApi *a)
{
 if(!a->display_draw || !a->power_read || !(a->capabilities&RUNTIME_CAP_DISPLAY) || a->should_stop())return;
 RuntimePowerReading p={0};int known=!a->power_read(&p,sizeof(p));
 uint16_t pixels[26*16];
 uint32_t phase=a->millis?a->millis()/100:0;
 status_battery_pixels(pixels,&p,known,phase,app_preferences(a).battery_percent);
 RuntimeDisplayDraw d={.op=DISPLAY_BITMAP,.x=STATUS_BATTERY_X,.y=STATUS_BATTERY_Y,.data.bitmap={pixels,26*16,26,16,26}};
 (void)a->display_draw(&d,sizeof(d));
}
