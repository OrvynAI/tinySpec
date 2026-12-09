#include "runtime_api.h"
#include "self_check.h"
#include "wifi_setup.h"
#include "ble_console.h"
#include "sensor_telemetry.h"
#include "spectrum_display.h"
#include "auto_backlight.h"
#include <stddef.h>
#include "app_preferences.h"
#define MULTI_CLICK_GAP_MS 350U
#define GLASS_DOUBLE_CLICK_GAP_MS 450U
#define STANDBY_CLICK_GAP_MS 650U
#define PAGE_LONG_PRESS_MS 800U
#define STANDBY_LONG_PRESS_MS 1500U
static void focus_page(const RuntimeApi *api,unsigned page)
{
 if(api->version>=0x10021 && api->size>=offsetof(RuntimeApi,plant_focus)+sizeof(api->plant_focus) && api->plant_focus)api->plant_focus(page==8);
 if(api->version>=0x10012 &&
    api->size>=offsetof(RuntimeApi,flicker_focus)+sizeof(api->flicker_focus) && api->flicker_focus)
  api->flicker_focus(page==5);
}
static void enter_connection_page(const RuntimeApi *api,unsigned page)
{
 if(page==3) {ble_console_shutdown(api);wifi_setup_enter(api);}
 else {wifi_setup_shutdown(api);ble_console_enter(api);}
}
static void switch_connection_tab(const RuntimeApi *api,unsigned *page)
{
 if(*page==3)*page=6;else *page=3;
 enter_connection_page(api,*page);
 if(api->version>=0x10010 && api->size>=offsetof(RuntimeApi,save_sleep_state)+sizeof(api->save_sleep_state) && api->save_sleep_state)
  api->save_sleep_state(*page);
}
int app_main(const RuntimeApi *api)
{
 static const char ok[] = "tinySpec hello: data/bss OK";
 static const char bad[] = "tinySpec hello: data/bss FAILED";
 if (!self_check()) { api->log(bad, sizeof(bad)-1); return 1; }
 api->log(ok, sizeof(ok)-1);
 int has_sleep_state=api->version>=0x10010 &&
  api->size>=offsetof(RuntimeApi,save_sleep_state)+sizeof(api->save_sleep_state);
 unsigned page=has_sleep_state && api->take_sleep_state?api->take_sleep_state():0;
 int calibration_resume=page==0x86;
 if(calibration_resume)page=6;
 if(page>9)page=0;
 RuntimeSettings preferences=app_preferences(api);
 if(!calibration_resume && preferences.start_page<8)page=preferences.start_page;
 if(page!=6 && !app_page_visible(api,&preferences,page))page=0;
 focus_page(api,page);
 if(has_sleep_state && api->save_sleep_state)api->save_sleep_state(page);
 if(page!=3 && page!=6)spectrum_display_init(api,page);
 wifi_setup_init(api);
 if(page==3 || page==6)enter_connection_page(api,page);
 auto_backlight_init(api);
 uint32_t pressed_at=0;
 uint32_t last_activity=api->millis();
 int holding=0,long_press=0,pending_click=0,combo=0,double_click=0,recent_click=0;
 int screen_off=0;
 int charging_view=0,charging_first=0,charging_dismissed=0,charging_wait_release=0;
 uint32_t released_at=0;
 while (!api->should_stop()) {
  unsigned previous_language=preferences.language;
  preferences=app_preferences(api);
  if(previous_language!=preferences.language && !screen_off && !charging_view && page!=3 && page!=6)spectrum_display_show(api,page);
  if(!screen_off)auto_backlight_poll(api);
  uint32_t sampled_at=api->millis();
  /* On older Runtime APIs, preserve USB host availability without dimming. */
  RuntimePowerReading power={0};
  int power_known=api->power_read && api->power_read(&power,sizeof(power))==0;
  int powered=power_known && (power.flags&RUNTIME_POWER_USB);
  if(power_known && (power.flags&RUNTIME_POWER_USB_HOST) && !auto_backlight_can_blank())last_activity=sampled_at;
  if(power_known && !powered)charging_dismissed=0;
  if(charging_view && power_known && !powered) {
   charging_view=0;focus_page(api,page);
   if(!screen_off)spectrum_display_show(api,page);
  }
  if(charging_wait_release) {
   if(api->key_pressed())goto poll_services;
   charging_wait_release=0;
  }
  if(!screen_off && charging_view) {
   if(api->key_pressed()) {
    charging_view=0;charging_dismissed=charging_wait_release=1;
    holding=long_press=pending_click=combo=double_click=recent_click=0;
    focus_page(api,page);spectrum_display_show(api,page);last_activity=sampled_at;
    goto poll_services;
   }
   if(preferences.idle_timeout_s && (uint32_t)(sampled_at-last_activity)>=preferences.idle_timeout_s*1000U)goto idle_standby;
   goto poll_services;
  }
  /* A page-switch press still belongs to navigation until the key is released. */
  if(!screen_off && !charging_dismissed && powered && (power.flags&RUNTIME_POWER_CHARGING) &&
     page!=3 && page!=6 && !ble_console_connected() && !wifi_setup_is_active(api) &&
     !spectrum_display_is_held() && api->display_draw && (api->capabilities&RUNTIME_CAP_DISPLAY) &&
     !api->key_pressed()) {
   charging_view=charging_first=1;holding=long_press=pending_click=combo=double_click=recent_click=0;
   focus_page(api,0);last_activity=sampled_at;goto poll_services;
  }
  if(screen_off) {
   if(!api->key_pressed())holding=0;
   else if(!holding) {
    auto_backlight_screen_on(api);
    screen_off=0;
    holding=long_press=1;
    last_activity=sampled_at;
   }
   /* A blanked USB session ends as soon as VBUS is removed. */
   if(screen_off && power_known && !powered)goto idle_standby;
   last_activity=sampled_at;
   goto poll_services;
  }
  if(api->key_pressed()) {
   last_activity=sampled_at;
   if(!holding) {
    holding=1;long_press=0;pressed_at=sampled_at;
    /* Single/double clicks settle promptly; standby remembers the first
     * release independently, even after its single click has executed. */
    double_click=(page==9?recent_click:pending_click) &&
     (uint32_t)(sampled_at-released_at)<=(page==9?GLASS_DOUBLE_CLICK_GAP_MS:MULTI_CLICK_GAP_MS);
    combo=recent_click && (uint32_t)(sampled_at-released_at)<=STANDBY_CLICK_GAP_MS;
    recent_click=0;
    if(pending_click && !combo) {
     if(page==3 || page==6)switch_connection_tab(api,&page);
     else spectrum_display_toggle_hold(api);
    }
    pending_click=0;
    if(page==0 && !combo)spectrum_hold_begin(sampled_at);
   }
   uint32_t long_press_ms=combo?STANDBY_LONG_PRESS_MS:PAGE_LONG_PRESS_MS;
   if(!long_press && (uint32_t)(sampled_at-pressed_at)>=long_press_ms) {
    long_press=1;
    if(combo) {
     spectrum_hold_cancel();
     if(powered && auto_backlight_screen_off(api)) {
      screen_off=1;
      goto poll_services;
     }
     wifi_setup_suspend(api);
     ble_console_shutdown(api);
     int32_t result=api->standby();
     if(result==1 || api->should_stop())break;
     if(result<0) {static const char error[]="standby failed";api->log(error,sizeof(error)-1);}
     if(page==3 || page==6)enter_connection_page(api,page);
     else {spectrum_display_show(api,page);wifi_setup_init(api);}
     last_activity=api->millis();
    } else if(page!=0 || !spectrum_hold_cycle(api)) {
     spectrum_hold_cancel();
     if(page==3)wifi_setup_leave(api);
     if(page==6)ble_console_leave(api);
     page=page==0?9:page==9 && api->version>=0x10021 && api->plant_focus && api->plant_cached?8:app_next_page(api,&preferences,(page==8 || page==9)?0:page);
     focus_page(api,page);
     if(has_sleep_state && api->save_sleep_state)api->save_sleep_state(page);
     if(page==3 || page==6)enter_connection_page(api,page);
     else spectrum_display_show(api,page);
    }
   }
   api->sleep_ms(page==9?5:20);
   continue;
  }
  if(holding) {
   last_activity=sampled_at;
   if(!long_press && (uint32_t)(sampled_at-pressed_at)>=(page==9?20U:30U)) {
    if(double_click) {
     if(page==3) {
      wifi_setup_connect_saved(api);
     } else if(page==9) {
      spectrum_display_glass_reference(api);
     } else if(page==0 && spectrum_display_is_held()) {
      if(preferences.double_click_record && api->recorder_control)goto start_recording;
     } else {
      spectrum_hold_cancel();
      /* Live spectrum stays on the CNN output; double click only records in HOLD. */
     }
    }
    else if(page==9) {
     /* Immediate release feedback; a later second click still restarts. */
     recent_click=1;released_at=sampled_at;pending_click=0;
     spectrum_display_toggle_hold(api);
    } else {pending_click=recent_click=1;released_at=sampled_at;}
   } else if(!long_press && combo) {
    /* A bounced second press does not consume the first valid click. */
    pending_click=page==9?0:double_click;recent_click=1;
   } else if(!long_press && page==0 && !pending_click) {
    spectrum_hold_abort_pending();
   }
  }
  holding=0;
  if(pending_click && (uint32_t)(sampled_at-released_at)>MULTI_CLICK_GAP_MS) {
   pending_click=0;
   if(page==3 || page==6)switch_connection_tab(api,&page);
   else spectrum_display_toggle_hold(api);
  }
  if(wifi_setup_is_active(api) || ble_console_connected())last_activity=sampled_at;
  if(preferences.idle_timeout_s && (uint32_t)(sampled_at-last_activity)>=preferences.idle_timeout_s*1000U) {
idle_standby:
   spectrum_hold_cancel();
   if(powered && auto_backlight_screen_off(api)) {
    screen_off=1;
    goto poll_services;
   }
   wifi_setup_suspend(api);
   ble_console_shutdown(api);
   int32_t result=api->standby();
   if(result==1 || api->should_stop()) break;
   if(result<0) {static const char error[]="standby failed"; api->log(error,sizeof(error)-1);}
   if(page==3 || page==6)enter_connection_page(api,page);
   else {spectrum_display_show(api,page);wifi_setup_init(api);}
   /* A cancelled/failed attempt gets a fresh timeout, avoiding retries
    * on every loop while keeping cooperative STOP handling intact. */
   last_activity=api->millis();
  }
poll_services:
  if(charging_view) {
   /* Runtime acquisition and USB management keep running; avoid measurement
    * page painters overwriting the charging overlay. */
   if(!screen_off)spectrum_display_charging(api,&power,power_known,sampled_at,charging_first);
   charging_first=0;api->sleep_ms(10);continue;
  }
  /* Keep sampling through the standby gesture window. A single click may
   * already have settled, but display/radio work must not hide its follow-up. */
  if(recent_click && (uint32_t)(api->millis()-released_at)<=STANDBY_CLICK_GAP_MS) {
   api->sleep_ms(page==9?5:10);
   continue;
  }
  if(page==0)spectrum_hold_poll(api,api->millis());
  wifi_setup_poll(api);
  if(wifi_setup_take_recorder_start() && api->recorder_control) {
start_recording:
   spectrum_hold_cancel();wifi_setup_suspend(api);ble_console_shutdown(api);
   RuntimeRecorderRequest request={.op=RECORDER_RUN};RuntimeRecorderResponse response={0};
   int32_t result=api->recorder_control(&request,sizeof(request),&response,sizeof(response));
   if(result<0) {static const char error[]="low-power recording failed";api->log(error,sizeof(error)-1);}
   if(api->should_stop())break;
   /* Recording owns the display and radios until it returns. */
   page=0;screen_off=0;holding=long_press=pending_click=combo=double_click=recent_click=0;
   focus_page(api,page);
   if(has_sleep_state && api->save_sleep_state)api->save_sleep_state(page);
   spectrum_display_show(api,page);wifi_setup_init(api);auto_backlight_init(api);
   while(api->key_pressed() && !api->should_stop())api->sleep_ms(20);
   last_activity=api->millis();
  }
  ble_console_poll(api);
  if(page!=3 && page!=6) {
   sensor_telemetry_poll(api);
   if(!screen_off)spectrum_display_animate(api);
  }
  /* Runtime samples independently; hello only checks cached snapshots. */
  api->sleep_ms(page==9?5:10);
 }
 ble_console_shutdown(api);
 wifi_setup_shutdown(api);
 return 0;
}
