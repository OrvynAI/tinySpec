#pragma once
#include <stdint.h>
#define SETTINGS_READ 0U
#define SETTINGS_WRITE 1U
#define SETTINGS_RESET 2U
/* API 1.45: use NULL and size 0. Returns the saved 0/1 value or a negative error. */
#define SETTINGS_FLASH_PAGE_READ 3U
#define SETTINGS_FLASH_PAGE_HIDE 4U
#define SETTINGS_FLASH_PAGE_SHOW 5U
/* The blue-light preference stores a hidden bit, defaulting to visible. */
#define SETTINGS_BLUE_PAGE_READ 6U
#define SETTINGS_BLUE_PAGE_SHOW 7U
#define SETTINGS_BLUE_PAGE_HIDE 8U
/* API 1.53: layout is a packed value passed in size with a NULL buffer.
 * Low nibbles are blue and flash slots plus one (zero means legacy order).
 * The high nibble selects an extended startup page, or zero for legacy startup. */
#define SETTINGS_PAGE_LAYOUT_READ 9U
#define SETTINGS_PAGE_LAYOUT_WRITE 10U
#define SETTINGS_VERSION 7U
#define SETTINGS_ALL_PAGE_COUNT 13U
#define SETTINGS_RESUME_PAGE 13U
static inline int settings_page_layout_valid(uint32_t layout)
{
 unsigned blue=layout&15U,flash=(layout>>4)&15U,start=layout>>8;
 return ((!blue && !flash) || (blue && flash && blue<=SETTINGS_ALL_PAGE_COUNT &&
          flash<=SETTINGS_ALL_PAGE_COUNT && blue!=flash)) &&
        (!start || (start>=8 && start<SETTINGS_ALL_PAGE_COUNT));
}
#define SETTINGS_V6_SIZE 96U
#define SETTINGS_V5_SIZE 88U
#define SETTINGS_PAGE_COUNT 10U
#define SETTINGS_LEGACY_PAGE_COUNT 8U
#define SETTINGS_V4_SIZE 84U
/* Spectrum, UV, flicker, light quality, plant, and glass page IDs. */
#define SETTINGS_HIDDEN_PAGE_MASK 945U
#define SETTINGS_V3_SIZE 76U
/* Versioned device preferences. No boot/Flash ABI. */
typedef struct {
 uint32_t version,battery_percent,blue_percent,backlight_auto,manual_permille;
 uint32_t idle_timeout_s,start_page,double_click_record,hold_window_ms;
 uint32_t page_order[SETTINGS_PAGE_COUNT];
 uint32_t ra_source; /* 0: reconstructed SPD (default), 1: CNN direct head */
 uint32_t language; /* 0: Chinese (default), 1: English */
 uint32_t show_chromaticity,show_debug; /* Include in the long-press rotation. */
 uint32_t hidden_pages; /* Bit at page ID, for the other measurement pages. */
 uint32_t boot_confirm; /* 0: direct start, 1: confirm battery key wake in IAP. */
} RuntimeSettings;
static inline RuntimeSettings runtime_settings_default(void)
{
 return (RuntimeSettings){.version=SETTINGS_VERSION,.battery_percent=1,.blue_percent=1,.backlight_auto=1,.manual_permille=125,
  .boot_confirm=1,.show_chromaticity=1,.idle_timeout_s=300,.start_page=8,.double_click_record=1,.hold_window_ms=3000,
  .page_order={0,9,8,7,5,1,4,2,3,6}};
}
/* Expand the persisted legacy order, IR slot and analysis-page slots. */
static inline void runtime_settings_page_order(const RuntimeSettings *s,unsigned ir_slot,uint32_t layout,
                                                unsigned order[SETTINGS_ALL_PAGE_COUNT])
{
 unsigned base[SETTINGS_PAGE_COUNT+1],count=0,glass=0;
 for(unsigned i=0;i<=SETTINGS_PAGE_COUNT;i++){
  if(i==ir_slot)base[count++]=12;
  if(i==SETTINGS_PAGE_COUNT)break;
  if(s->page_order[i]==9)glass=count;
  base[count++]=s->page_order[i];
 }
 unsigned blue=glass+1,flash=glass+2;
 if(layout&255){blue=(layout&15)-1;flash=((layout>>4)&15)-1;}
 unsigned slot=0;
 for(unsigned i=0;i<SETTINGS_ALL_PAGE_COUNT;i++)
  order[i]=i==blue?10:i==flash?11:base[slot++];
}
/* Preserve the original adjacency when migrating from an eight-page order. */
static inline void runtime_settings_expand_page_order(RuntimeSettings *s)
{
 unsigned insert=SETTINGS_LEGACY_PAGE_COUNT;
 for(unsigned i=0;i<SETTINGS_LEGACY_PAGE_COUNT;i++){
  if(s->page_order[i]==0){insert=i+1;break;}
 }
 for(unsigned i=SETTINGS_LEGACY_PAGE_COUNT;i>insert;i--)s->page_order[i+1]=s->page_order[i-1];
 s->page_order[insert]=9;
 s->page_order[insert+1]=8;
}
static inline int runtime_settings_valid(const RuntimeSettings *s)
{
 if(!s || s->version!=SETTINGS_VERSION || s->boot_confirm>1 || (s->hidden_pages & ~SETTINGS_HIDDEN_PAGE_MASK) || s->show_chromaticity>1 || s->show_debug>1 || s->language>1 || s->ra_source>1 || s->battery_percent>1 || s->blue_percent>1 || s->backlight_auto>1 ||
    s->manual_permille<10 || s->manual_permille>1000 || s->idle_timeout_s>3600 ||
    (s->idle_timeout_s && s->idle_timeout_s<30) || s->start_page>8 ||
    s->double_click_record>1 || s->hold_window_ms<500 || s->hold_window_ms>10000)return 0;
 unsigned seen=0;
 for(unsigned i=0;i<SETTINGS_PAGE_COUNT;i++){if(s->page_order[i]>=SETTINGS_PAGE_COUNT || (seen&(1U<<s->page_order[i])))return 0;seen|=1U<<s->page_order[i];}
 return seen==(1U<<SETTINGS_PAGE_COUNT)-1U;
}
