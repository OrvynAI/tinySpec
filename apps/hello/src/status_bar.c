#include "status_bar.h"
#include <stddef.h>
#include "display_layout.h"
#include "status_icons.h"
static uint16_t wifi_color,bluetooth_color,ha_color;
static uint16_t ha_query_tick;
static void paint(const RuntimeApi *a)
{
 if(!a->display_draw || !(a->capabilities&RUNTIME_CAP_DISPLAY) || a->should_stop())return;
 enum {WIDTH=STATUS_RADIO_RIGHT_X-STATUS_RADIO_LEFT_X+16};
 uint16_t pixels[WIDTH*2];
 /* Compose the full strip before transfer: removed icons leave no ghost,
  * and a remaining icon moves without a separate clear/paint flash. */
 for(unsigned row=0;row<16;row+=2) {
  if(a->should_stop())return;
  for(unsigned i=0;i<WIDTH*2;i++)pixels[i]=0;
  for(unsigned radio=0;radio<3;radio++) {
   uint16_t color=radio==2?((wifi_color || bluetooth_color)?0:ha_color):radio?wifi_color:bluetooth_color;
   if(!color)continue;
   const uint8_t *mask=radio==2?status_house_16:radio?status_wifi_16:status_bluetooth_16;
   unsigned offset=(!radio && wifi_color)?0:WIDTH-16;
   for(unsigned y=0;y<2;y++)for(unsigned x=0;x<16;x++) {
    unsigned index=(row+y)*16+x,packed=mask[index/2];
    unsigned alpha=index%2?packed&15:packed>>4;
    unsigned r=(((color>>11)&31)*alpha+7)/15;
    unsigned g=(((color>>5)&63)*alpha+7)/15;
    unsigned b=((color&31)*alpha+7)/15;
    pixels[y*WIDTH+offset+x]=(uint16_t)((r<<11)|(g<<5)|b);
   }
  }
  RuntimeDisplayDraw d={.op=DISPLAY_BITMAP,.x=STATUS_RADIO_LEFT_X,.y=STATUS_RADIO_Y+(int)row,
   .data.bitmap={pixels,WIDTH*2,WIDTH,2,WIDTH}};
  if(a->display_draw(&d,sizeof(d)))return;
 }
}
void status_bar_wifi(const RuntimeApi *a,int opened,int linked)
{wifi_color=opened?(linked?STATUS_LINKED:STATUS_READY):0;paint(a);}
void status_bar_bluetooth(const RuntimeApi *a,int opened,int linked)
{bluetooth_color=opened?(linked?STATUS_LINKED:STATUS_READY):0;paint(a);}

void status_bar_poll(const RuntimeApi *a)
{
 uint16_t tick=(uint16_t)(a->millis()/1000U+1U);
 if(ha_query_tick==tick)return;
 ha_query_tick=tick;
 uint32_t storage[(RUNTIME_QUERY_MAX+3)/4];
 uint8_t *reply=(uint8_t *)storage;uint32_t written=0;
 /* HA_MQTT is a cached status query: it never opens either radio. */
 ha_color=0;
 if(a->query_read && !a->query_read(RUNTIME_COMMAND_HA_MQTT,NULL,0,reply,sizeof(storage),&written) &&
    written==72 && reply[0]==3 && reply[1])
  ha_color=reply[2]?0x07e0:0x7bef;
 if(ha_color && a->query_read) {
  uint8_t request=12;
  if(!a->query_read(RUNTIME_COMMAND_HA_MQTT,&request,1,reply,sizeof(storage),&written) &&
     written==4 && (reply[0]==1 || reply[0]==2) && reply[1])ha_color=0;
 }
 paint(a);
}
