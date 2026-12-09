#include "status_bar.h"
#include "display_layout.h"
#include "status_icons.h"
static uint16_t wifi_color,bluetooth_color;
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
  for(unsigned radio=0;radio<2;radio++) {
   uint16_t color=radio?wifi_color:bluetooth_color;
   if(!color)continue;
   const uint8_t *mask=radio?status_wifi_16:status_bluetooth_16;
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
