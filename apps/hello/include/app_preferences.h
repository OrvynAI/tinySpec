#pragma once
#include "runtime_api.h"
#include <stddef.h>
#define APP_PAGE_BLUE_LIGHT 10U
#define APP_PAGE_FLASH 11U
#define APP_PAGE_IR 12U
static inline int32_t app_ir_preference(const RuntimeApi *api,int32_t value)
{
 if(api->version<0x1002f || !(api->capabilities&RUNTIME_CAP_SPECTRAL) ||
    api->size<offsetof(RuntimeApi,ir_preference)+sizeof(api->ir_preference) ||
    !api->ir_cached || !api->ir_preference)return -1;
 return api->ir_preference(value);
}
static inline int app_preferences_supported(const RuntimeApi *a)
{
 return a->version>=0x10028 && a->size>=offsetof(RuntimeApi,settings_control)+sizeof(a->settings_control) && a->settings_control;
}
static inline RuntimeSettings app_preferences(const RuntimeApi *a)
{
 RuntimeSettings s=runtime_settings_default();
 if(app_preferences_supported(a)) {
  RuntimeSettings next;
  if(!a->settings_control(SETTINGS_READ,&next,sizeof(next)) && runtime_settings_valid(&next))s=next;
 }
 return s;
}
static inline int32_t app_flash_page_preference(const RuntimeApi *api,uint32_t op)
{
 if(api->version<0x1002d || !app_preferences_supported(api) ||
    !(api->capabilities&RUNTIME_CAP_SPECTRAL) ||
    api->size<offsetof(RuntimeApi,flash_control)+sizeof(api->flash_control) ||
    !api->flash_control)return -1;
 return api->settings_control(op,NULL,0);
}
static inline int32_t app_blue_page_hidden(const RuntimeApi *api)
{
 return app_preferences_supported(api)?api->settings_control(SETTINGS_BLUE_PAGE_READ,NULL,0):-1;
}
static inline int app_blue_page_supported(const RuntimeApi *api)
{
 return (api->capabilities&RUNTIME_CAP_SPECTRAL) && api->version>=0x1001f &&
        api->size>=offsetof(RuntimeApi,spectrum_cached)+sizeof(api->spectrum_cached) &&
        api->spectrum_cached && api->sensor_cached;
}
static inline int app_page_supported(const RuntimeApi *api,unsigned page)
{
 if(page==APP_PAGE_IR)return app_ir_preference(api,-1)>=0;
 if(page==APP_PAGE_FLASH)return app_flash_page_preference(api,SETTINGS_FLASH_PAGE_READ)>=0;
 if(page==APP_PAGE_BLUE_LIGHT)return app_blue_page_supported(api);
 if(page==3)return (api->capabilities&RUNTIME_CAP_WIFI)!=0;
 if(page==6)return (api->capabilities&RUNTIME_CAP_BLE)!=0 && api->ble_control!=0;
 return page<SETTINGS_PAGE_COUNT &&
  (page!=4 || runtime_has_uv(api)) &&
  (page!=8 || (api->version>=0x10021 && api->plant_focus && api->plant_cached));
}
static inline int app_page_visible(const RuntimeApi *api,const RuntimeSettings *s,unsigned page)
{
 if(page==APP_PAGE_IR){int32_t ir=app_ir_preference(api,-1);return ir>=0 && !(ir&1);}
 if(page==APP_PAGE_FLASH)
  return app_flash_page_preference(api,SETTINGS_FLASH_PAGE_READ)==1;
 if(page==APP_PAGE_BLUE_LIGHT)
  return app_blue_page_supported(api) && app_blue_page_hidden(api)!=1;
 return page<SETTINGS_PAGE_COUNT && page!=6 && !(s->hidden_pages & (1U<<page)) &&
  (page!=4 || runtime_has_uv(api)) &&
  (page!=8 || (api->version>=0x10021 && api->plant_focus && api->plant_cached)) &&
  (page!=1 || s->show_chromaticity) && (page!=2 || s->show_debug);
}
static inline int32_t app_page_layout(const RuntimeApi *api,uint32_t op,uint32_t value)
{
 return api->version>=0x10035 && app_preferences_supported(api)?api->settings_control(op,NULL,value):-1;
}
static inline unsigned app_start_page(const RuntimeApi *api,const RuntimeSettings *s)
{
 if(s->start_page<8)return s->start_page;
 int32_t layout=app_page_layout(api,SETTINGS_PAGE_LAYOUT_READ,0);
 return layout>0 && (layout>>8)?(unsigned)layout>>8:SETTINGS_RESUME_PAGE;
}
static inline void app_page_order(const RuntimeSettings *s,int32_t ir,int32_t layout,
                                 unsigned order[SETTINGS_ALL_PAGE_COUNT])
{
 runtime_settings_page_order(s,ir>=0?(unsigned)ir/2:IR_PAGE_DEFAULT/2,
                             layout>0?(uint32_t)layout:0,order);
}
static inline unsigned app_next_page(const RuntimeApi *api,const RuntimeSettings *s,unsigned page)
{
 if(page==6)page=3; /* Bluetooth is the second tab of the connection page. */
 unsigned order[SETTINGS_ALL_PAGE_COUNT];
 app_page_order(s,app_ir_preference(api,-1),app_page_layout(api,SETTINGS_PAGE_LAYOUT_READ,0),order);
 for(unsigned i=0;i<SETTINGS_ALL_PAGE_COUNT;i++)if(order[i]==page) {
  for(unsigned step=1;step<=SETTINGS_ALL_PAGE_COUNT;step++){
   unsigned next=order[(i+step)%SETTINGS_ALL_PAGE_COUNT];
   if(app_page_visible(api,s,next))return next;
  }
 }
 return 3;
}

static inline unsigned app_previous_page(const RuntimeApi *api,const RuntimeSettings *s,unsigned page)
{
 if(page==6)page=3;
 unsigned order[SETTINGS_ALL_PAGE_COUNT];
 app_page_order(s,app_ir_preference(api,-1),app_page_layout(api,SETTINGS_PAGE_LAYOUT_READ,0),order);
 for(unsigned i=0;i<SETTINGS_ALL_PAGE_COUNT;i++)if(order[i]==page) {
  for(unsigned step=1;step<=SETTINGS_ALL_PAGE_COUNT;step++) {
   unsigned previous=order[(i+SETTINGS_ALL_PAGE_COUNT-step)%SETTINGS_ALL_PAGE_COUNT];
   if(app_page_visible(api,s,previous))return previous;
  }
 }
 return 3;
}

static inline int32_t app_spectrum_peak_preference(const RuntimeApi *api,int32_t value)
{
 if(api->version<0x10029 ||
    api->size<offsetof(RuntimeApi,spectrum_peak_preference)+sizeof(api->spectrum_peak_preference) ||
    !api->spectrum_peak_preference)return -1;
 return api->spectrum_peak_preference(value);
}
