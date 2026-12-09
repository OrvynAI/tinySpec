#pragma once
#include "runtime_api.h"
#include <stddef.h>
static inline int app_preferences_supported(const RuntimeApi *a)
{
 return a->version>=0x10023 && a->size>=offsetof(RuntimeApi,settings_control)+sizeof(a->settings_control) && a->settings_control;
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
/* Advanced pages are opt-in through the explicit startup-page setting. */
static inline int app_page_visible(const RuntimeApi *api,const RuntimeSettings *s,unsigned page)
{
 return page!=6 && (page!=4 || runtime_has_uv(api)) &&
  ((page!=2 && page!=1) || s->start_page==page);
}
static inline unsigned app_next_page(const RuntimeApi *api,const RuntimeSettings *s,unsigned page)
{
 if(page==6)page=3; /* Bluetooth is the second tab of the connection page. */
 for(unsigned i=0;i<8;i++)if(s->page_order[i]==page) {
  for(unsigned step=1;step<=8;step++) {
   unsigned next=s->page_order[(i+step)%8];
   if(app_page_visible(api,s,next))return next;
  }
 }
 return 0;
}
