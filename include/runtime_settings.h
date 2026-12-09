#pragma once
#include <stdint.h>
#define SETTINGS_READ 0U
#define SETTINGS_WRITE 1U
#define SETTINGS_RESET 2U
/* Versioned device preferences; all pages remain reachable. No boot/Flash ABI. */
typedef struct {
 uint32_t version,battery_percent,blue_percent,backlight_auto,manual_permille;
 uint32_t idle_timeout_s,start_page,double_click_record,hold_window_ms;
 uint32_t page_order[8];
 uint32_t ra_source; /* 0: reconstructed SPD (default), 1: CNN direct head */
 uint32_t language; /* 0: Chinese (default), 1: English */
} RuntimeSettings;
static inline RuntimeSettings runtime_settings_default(void)
{
 return (RuntimeSettings){.version=3,.battery_percent=1,.blue_percent=1,.backlight_auto=1,.manual_permille=125,
  .idle_timeout_s=300,.start_page=8,.double_click_record=1,.hold_window_ms=3000,
  .page_order={0,7,5,1,4,2,3,6}};
}
static inline int runtime_settings_valid(const RuntimeSettings *s)
{
 if(!s || s->version!=3 || s->language>1 || s->ra_source>1 || s->battery_percent>1 || s->blue_percent>1 || s->backlight_auto>1 ||
    s->manual_permille<10 || s->manual_permille>1000 || s->idle_timeout_s>3600 ||
    (s->idle_timeout_s && s->idle_timeout_s<30) || s->start_page>8 ||
    s->double_click_record>1 || s->hold_window_ms<500 || s->hold_window_ms>10000)return 0;
 unsigned seen=0;
 for(unsigned i=0;i<8;i++){if(s->page_order[i]>7 || (seen&(1U<<s->page_order[i])))return 0;seen|=1U<<s->page_order[i];}
 return seen==255;
}
