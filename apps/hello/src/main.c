#include "runtime_api.h"
#include "self_check.h"
#include "wifi_setup.h"
#include "status_bar.h"
#include "ble_console.h"
#include "ha_console.h"
static HaConsole *connection_state;
#define connection_ha (connection_state->selected)
#include "sensor_telemetry.h"
#include "spectrum_display.h"
#include "auto_backlight.h"
#include "recorder_start.h"
#include "rtc_model.h"
#include <stddef.h>
#include "app_preferences.h"
#include "remote_notice_ui.h"
#define BOOT_CLOCK_DURATION_MS 5000U
#define REMOTE_NOTICE_TIMEOUT_MS 10000U
#define REMOTE_SESSION_TIMEOUT_MS 6000U
#define MULTI_CLICK_GAP_MS 350U
#define GLASS_DOUBLE_CLICK_GAP_MS 450U
#define STANDBY_CLICK_GAP_MS 650U
#define PAGE_LONG_PRESS_MS 800U
#define STANDBY_LONG_PRESS_MS 1500U
#define REMOTE_CLICK_MS 100U
#define REMOTE_CLICK_GAP_MS 120U
#define REMOTE_LONG_MS (PAGE_LONG_PRESS_MS+200U)
/* FLASH_STOP shares the sensor lock. Never wait for it in key handling. */
static int flash_stop_pending;
static void page_demand(const RuntimeApi *api,unsigned page,int automatic,int blank)
{
 if(api->version<0x1002c || api->size<offsetof(RuntimeApi,sensor_demand)+sizeof(api->sensor_demand) ||
    !api->sensor_demand)return;
 unsigned mask=0;
 if(!blank && page!=APP_PAGE_FLASH) {
  switch(page) {
  case 0:case 1:case 2:case 7:case APP_PAGE_BLUE_LIGHT:mask=SENSOR_NEED_SPECTRUM;break;
  case 4:mask=SENSOR_NEED_UV;break;
  case 5:mask=SENSOR_NEED_FLICKER;break;
  case 8:mask=SENSOR_NEED_PLANT|SENSOR_NEED_UV;break;
  case APP_PAGE_IR:mask=SENSOR_NEED_IR;break;
  case 9:mask=SENSOR_NEED_SPECTRUM|SENSOR_NEED_UV;break;
  }
  if(automatic) {
   if(runtime_has_uv(api))mask|=SENSOR_NEED_ALS;
   else if(page!=5 && page!=APP_PAGE_IR)mask|=SENSOR_NEED_SPECTRUM;
  }
 }
 api->sensor_demand(mask,0);
}
static void poll_flash_stop(const RuntimeApi *api)
{
 if(!flash_stop_pending || api->should_stop())return;
 RuntimeFlashReading f;
 flash_stop_pending=api->flash_control(FLASH_STOP,0,0,&f,sizeof(f))==RUNTIME_SENSOR_BUSY;
}
static void focus_page(const RuntimeApi *api,unsigned page)
{
 flash_stop_pending=page!=APP_PAGE_FLASH && api->version>=0x1002b &&
  api->size>=offsetof(RuntimeApi,flash_control)+sizeof(api->flash_control) && api->flash_control;
 poll_flash_stop(api);
 if(api->version>=0x10021 && api->size>=offsetof(RuntimeApi,plant_focus)+sizeof(api->plant_focus) && api->plant_focus)api->plant_focus(page==8);
 if(api->version>=0x10012 &&
    api->size>=offsetof(RuntimeApi,flicker_focus)+sizeof(api->flicker_focus) && api->flicker_focus)
  api->flicker_focus(page==5 && api->version<0x1002c);
}
static void enter_connection_page(const RuntimeApi *api,unsigned page)
{
 if(page==3) {ble_console_shutdown(api);wifi_setup_enter(api);}
 else if(connection_ha) {
  ble_console_shutdown(api);wifi_setup_shutdown(api);
  status_bar_wifi(api,0,0);status_bar_bluetooth(api,0,0);
  ha_console_enter(api,connection_state);
 } else {
  ble_console_show_starting(api);
  wifi_setup_shutdown(api);
  ble_console_enter(api);
 }
}
static void navigate_page(const RuntimeApi *api,unsigned from,unsigned to,int save_sleep_state)
{
 spectrum_hold_cancel();
 if(from!=6 || to!=6)connection_ha=0;
 if(from==3 && to!=6)wifi_setup_leave(api);
 if(from==6)ble_console_leave(api);
 focus_page(api,to);
 if(save_sleep_state && api->save_sleep_state)api->save_sleep_state(to);
 if(to==3 || to==6)enter_connection_page(api,to);
 else spectrum_display_show(api,to);
}
static unsigned remote_page_mask(const RuntimeApi *api,const RuntimeSettings *preferences)
{
 (void)preferences;
 unsigned available=0;
 for(unsigned page=0;page<RUNTIME_REMOTE_PAGE_COUNT;page++) {
  if(app_page_supported(api,page))available|=1U<<page;
 }
 return available;
}
static void switch_connection_tab(const RuntimeApi *api,unsigned *page)
{
 if(*page==3){*page=6;connection_ha=0;}
 else if(!connection_ha)connection_ha=1;
 else {*page=3;connection_ha=0;}
 enter_connection_page(api,*page);
 if(api->version>=0x10010 && api->size>=offsetof(RuntimeApi,save_sleep_state)+sizeof(api->save_sleep_state) && api->save_sleep_state)
  api->save_sleep_state(*page);
}
typedef enum {
 BOOT_CLOCK_SKIP=0,
 BOOT_CLOCK_START=1,
 BOOT_CLOCK_SLEEP_BLANK=2,
 BOOT_CLOCK_STOP=3
} BootClockResult;
static uint32_t boot_le32(const uint8_t *p)
{
 return (uint32_t)p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24);
}
static BootClockResult boot_clock_gate(const RuntimeApi *api,int calibration_resume)
{
 if(calibration_resume || !api->display_draw || !(api->capabilities&RUNTIME_CAP_DISPLAY))return BOOT_CLOCK_SKIP;
 if(api->version<0x1002a || api->size<offsetof(RuntimeApi,query_read)+sizeof(api->query_read) || !api->query_read)
  return BOOT_CLOCK_SKIP;
 uint32_t reply_words[RUNTIME_QUERY_MAX/4];
 uint8_t *reply=(uint8_t *)reply_words;
 uint32_t written=0;
 uint8_t req=0;
 if(api->query_read(RUNTIME_COMMAND_RTC,&req,1,reply,RUNTIME_QUERY_MAX,&written)!=0 || written!=56)
  return BOOT_CLOCK_SKIP;
 uint32_t version=boot_le32(reply),valid=boot_le32(reply+4),sources=boot_le32(reply+8);
 if(version!=1 || !(sources&RTC_APP_BOOT_SCREEN))return BOOT_CLOCK_SKIP;
 int64_t base_utc_ms=0;
 if(valid==1) {
  uint64_t lo=boot_le32(reply+16),hi=boot_le32(reply+20);
  base_utc_ms=(int64_t)(lo|(hi<<32));
 }
 int32_t tz_min=RTC_DEFAULT_TZ_MIN;
 req=3;written=0;
 if(api->query_read(RUNTIME_COMMAND_RTC,&req,1,reply,RUNTIME_QUERY_MAX,&written)==0 && written==4) {
  int32_t candidate=(int32_t)boot_le32(reply);
  if(rtc_tz_valid(candidate))tz_min=candidate;
 }
 page_demand(api,0,0,1);
 RuntimePowerReading power={0};
 int power_known=api->power_read && api->power_read(&power,sizeof(power))==0;
 uint32_t started=api->millis(),last_power=started;
 int armed=!api->key_pressed();
 unsigned release_streak=armed?2:0,press_streak=0;
 spectrum_display_boot_clock(api,base_utc_ms,tz_min,valid==1,0,BOOT_CLOCK_DURATION_MS,
                             armed,&power,power_known,1);
 auto_backlight_init(api);
 while(!api->should_stop()) {
  int key_down=api->key_pressed();
  if(!armed) {
   if(!key_down){if(++release_streak>=2)armed=1;}
   else release_streak=0;
  } else {
   if(key_down) {
    if(++press_streak>=2) {
     while(api->key_pressed() && !api->should_stop())api->sleep_ms(15);
     return api->should_stop()?BOOT_CLOCK_STOP:BOOT_CLOCK_START;
    }
   } else press_streak=0;
  }
  uint32_t now=api->millis(),elapsed=now-started;
  if(elapsed>=BOOT_CLOCK_DURATION_MS) {
   power_known=api->power_read && api->power_read(&power,sizeof(power))==0;
   int powered=power_known && (power.flags&RUNTIME_POWER_USB);
   if(powered && auto_backlight_screen_off(api))return BOOT_CLOCK_SLEEP_BLANK;
   int32_t result=api->standby();
   if(result==1 || api->should_stop())return BOOT_CLOCK_STOP;
   return BOOT_CLOCK_START;
  }
  if((uint32_t)(now-last_power)>=250) {
   power_known=api->power_read && api->power_read(&power,sizeof(power))==0;
   last_power=now;
  }
  int64_t now_utc=valid==1?base_utc_ms+(int64_t)elapsed:0;
  spectrum_display_boot_clock(api,now_utc,tz_min,valid==1,elapsed,BOOT_CLOCK_DURATION_MS,
                              armed,&power,power_known,0);
  api->sleep_ms(15);
 }
 return BOOT_CLOCK_STOP;
}
int app_main(const RuntimeApi *api)
{
 HaConsole connection={0};connection_state=&connection;
 static const char ok[] = "tinySpec hello: data/bss OK";
 static const char bad[] = "tinySpec hello: data/bss FAILED";
 int ble_recording=0,plant_recording=0;
 if (!self_check()) { api->log(bad, sizeof(bad)-1); return 1; }
 api->log(ok, sizeof(ok)-1);
 int has_sleep_state=api->version>=0x10010 &&
  api->size>=offsetof(RuntimeApi,save_sleep_state)+sizeof(api->save_sleep_state);
 unsigned page=has_sleep_state && api->take_sleep_state?api->take_sleep_state():0;
 int update_resume=page==0x87;
 int calibration_resume=page==0x86 || update_resume;
 if(calibration_resume)page=6;
 if(page>APP_PAGE_IR)page=0;
 RuntimeSettings preferences=app_preferences(api);
 unsigned start_page=app_start_page(api,&preferences);
 if(!calibration_resume && start_page!=SETTINGS_RESUME_PAGE)page=start_page;
 if(page!=6 && !app_page_visible(api,&preferences,page))page=app_page_visible(api,&preferences,0)?0:3;
 BootClockResult boot_result=boot_clock_gate(api,calibration_resume);
 if(boot_result==BOOT_CLOCK_STOP)return 0;
 focus_page(api,page);
 if(has_sleep_state && api->save_sleep_state)api->save_sleep_state(page);
 if(page!=3 && page!=6)spectrum_display_init(api,page);
 wifi_setup_init(api);
 if(page==3 || page==6)enter_connection_page(api,page);
 if(boot_result!=BOOT_CLOCK_SLEEP_BLANK)auto_backlight_init(api);
 uint32_t pressed_at=0;
 uint32_t last_activity=api->millis();
 int holding=0,long_press=0,pending_click=0,combo=0,double_click=0,recent_click=0;
 int screen_off=boot_result==BOOT_CLOCK_SLEEP_BLANK;
 int remote_standby=0,remote_notice=0,remote_standby_wireless=0,remote_sync_enabled=0,usb_remote_session=0,remote_revoke_pulse=0;
 uint32_t remote_notice_at=0,usb_remote_last_rx=0;
 int charging_view=0,charging_first=0,charging_dismissed=0,charging_wait_release=0;
 int usb_power_seen=0,usb_was_powered=0;
 uint32_t released_at=0;
 unsigned remote_gesture=0;
 uint32_t remote_started=0;
 const int has_runtime_keys=api->version>=0x1003a &&
  api->size>=offsetof(RuntimeApi,read_key)+sizeof(api->read_key) && api->read_key;
 int reset_runtime_keys=1;
 const int has_remote_key=api->version>=0x10031 &&
  api->size>=offsetof(RuntimeApi,take_remote_key)+sizeof(api->take_remote_key) && api->take_remote_key;
 const int has_page_status=api->version>=0x10033 &&
  api->size>=offsetof(RuntimeApi,publish_app_page)+sizeof(api->publish_app_page) && api->publish_app_page;
 while (!api->should_stop()) {
  poll_flash_stop(api);
  unsigned previous_language=preferences.language;
  preferences=app_preferences(api);
  if(previous_language!=preferences.language && !screen_off && !remote_standby && !charging_view && page!=3 && page!=6)spectrum_display_show(api,page);
  page_demand(api,(charging_view || remote_standby)?3:page,preferences.backlight_auto,screen_off || remote_standby);
  if(!screen_off && !remote_standby && page!=APP_PAGE_FLASH)auto_backlight_poll(api);
  uint32_t sampled_at=api->millis();
  RuntimeKeyEvent key_event={0};
  int key_down;
  if(has_runtime_keys) {
   uint32_t policy=(page==9?RUNTIME_KEY_GLASS:0) |
    ((screen_off || charging_view || remote_standby)?RUNTIME_KEY_BASIC:0);
   int32_t result=api->read_key(policy|(reset_runtime_keys?RUNTIME_KEY_RESET:0),&key_event,sizeof(key_event));
   reset_runtime_keys=0;
   if(result<0){api->sleep_ms(10);continue;}
   key_down=(key_event.flags&RUNTIME_KEY_DOWN)!=0;
   if(key_event.flags&RUNTIME_KEY_SYNC) {
    holding=long_press=key_down;pending_click=combo=double_click=recent_click=0;
    if(page==0)spectrum_hold_abort_pending();
   }
   if(!key_down && key_event.gesture==RUNTIME_KEY_NONE)holding=0;
   if(key_down || key_event.gesture || (key_event.flags&RUNTIME_KEY_BUSY))last_activity=sampled_at;
  } else key_down=api->key_pressed();
  if(has_remote_key) {
   /* Do not add a virtual pulse to a physical gesture or an earlier click.
    * A real press immediately takes priority. */
   if(key_down)remote_gesture=0;
   const unsigned available=remote_page_mask(api,&preferences)|(1U<<page);
   if(has_page_status)api->publish_app_page(page,available);
   unsigned remote_ready=0;
   if(!key_down && !(key_event.flags&RUNTIME_KEY_BUSY) && !remote_gesture && !holding && !pending_click && !charging_wait_release &&
      (!recent_click || sampled_at-released_at>STANDBY_CLICK_GAP_MS)) {
    remote_ready=1U|(available<<1);
   }
   const unsigned requested=api->take_remote_key(remote_ready|(remote_revoke_pulse?RUNTIME_REMOTE_REVOKE_BIT:0U));
   remote_revoke_pulse=0;
   if(requested==RUNTIME_REMOTE_RECORDER_START && recorder_start_check(api)==0)goto start_recording;
   if(requested==RUNTIME_REMOTE_RECORDER_START)continue;
   if(requested==RUNTIME_REMOTE_PLANT_RECORDER_START) {
    if(api->plant_cached && (api->capabilities&RUNTIME_CAP_SPECTRAL) && recorder_start_check(api)==0) {
     plant_recording=1;ble_recording=0;goto start_recording;
    }
    continue;
   }
   if(requested==RUNTIME_REMOTE_STA_CONNECT) {
    if(screen_off)auto_backlight_screen_on(api);
    if(charging_view)charging_dismissed=1;
    screen_off=charging_view=recent_click=0;
    last_activity=sampled_at;
    spectrum_hold_cancel();
    ble_console_shutdown(api);
    if(page!=3) {
     page=3;focus_page(api,page);
     page_demand(api,page,preferences.backlight_auto,0);
    }
    wifi_setup_enter(api);
    wifi_setup_reconnect_saved(api);
    continue;
   }
   if(requested==RUNTIME_REMOTE_RELEASE) {
    wifi_setup_clear_client();
    usb_remote_session=0;
    int was_remote=remote_standby || remote_notice || screen_off;
    remote_standby=remote_notice=remote_standby_wireless=0;
    remote_sync_enabled=ble_console_connected()?1:0;
    if(screen_off){auto_backlight_screen_on(api);screen_off=0;}
    holding=long_press=pending_click=combo=double_click=recent_click=0;
    if(was_remote) {
     focus_page(api,page);
     if(page==3 || page==6)enter_connection_page(api,page);
     else spectrum_display_show(api,page);
    }
    last_activity=sampled_at;
    continue;
   }
   if(requested==RUNTIME_REMOTE_STANDBY) {
    int wireless_now=wifi_setup_has_client(api) || ble_console_connected();
    if(!wireless_now){usb_remote_session=1;usb_remote_last_rx=sampled_at;}
    remote_standby=1;remote_notice=0;remote_sync_enabled=0;
    remote_standby_wireless=1;
    spectrum_hold_cancel();
    if(charging_view)charging_dismissed=1;
    charging_view=0;
    holding=long_press=pending_click=combo=double_click=recent_click=0;
    focus_page(api,0);
    page_demand(api,3,0,1);
    if(!screen_off)(void)auto_backlight_screen_off(api);
    screen_off=1;
    last_activity=sampled_at;
    continue;
   }
   if(requested>=RUNTIME_REMOTE_PAGE_BASE && requested<RUNTIME_REMOTE_PAGE_BASE+RUNTIME_REMOTE_PAGE_COUNT) {
    unsigned target=requested-RUNTIME_REMOTE_PAGE_BASE;
    if(remote_ready&(1U<<(target+1))) {
     int redraw=target!=page || (target==6 && connection_ha) || charging_view || screen_off || remote_standby || remote_notice;
     if(target==6)connection_ha=0;
     if(screen_off)auto_backlight_screen_on(api);
     if(charging_view)charging_dismissed=1;
     if(!wifi_setup_has_client(api) && !ble_console_connected()){usb_remote_session=1;usb_remote_last_rx=sampled_at;}
     screen_off=charging_view=recent_click=remote_standby=remote_notice=remote_standby_wireless=0;
     remote_sync_enabled=1;
     last_activity=sampled_at;
     if(redraw) {
      navigate_page(api,page,target,has_sleep_state);
      page=target;
      page_demand(api,page,preferences.backlight_auto,0);
     }
    }
    continue;
   }
   /* The PPFD display can occupy much of a simulated key pulse. Apply the
    * already decoded USB/BLE/Wi-Fi gesture as a single App action. */
   if(page==8 && !key_down && !charging_view && !screen_off &&
      (requested==RUNTIME_REMOTE_KEY_CLICK || requested==RUNTIME_REMOTE_KEY_DOUBLE_CLICK)) {
    if(requested==RUNTIME_REMOTE_KEY_DOUBLE_CLICK) {
     if(api->version>=0x10036 && api->recorder_control){plant_recording=1;goto start_recording;}
    } else spectrum_display_toggle_hold(api);
    last_activity=sampled_at;
    continue;
   }
   if(has_runtime_keys && requested>=RUNTIME_REMOTE_KEY_CLICK && requested<=RUNTIME_REMOTE_KEY_LONG_PRESS) {
    key_event=(RuntimeKeyEvent){sampled_at,requested==RUNTIME_REMOTE_KEY_CLICK?RUNTIME_KEY_CLICK:
     requested==RUNTIME_REMOTE_KEY_DOUBLE_CLICK?RUNTIME_KEY_DOUBLE:RUNTIME_KEY_LONG,0};
   } else if(requested) {remote_started=sampled_at;remote_gesture=requested;}
   if(remote_gesture) {
    const uint32_t elapsed=sampled_at-remote_started;
    if(remote_gesture==RUNTIME_REMOTE_KEY_LONG_PRESS) {
     key_down=elapsed<REMOTE_LONG_MS || (holding && !long_press);
    } else if(remote_gesture==RUNTIME_REMOTE_KEY_DOUBLE_CLICK) {
     key_down=elapsed<REMOTE_CLICK_MS ||
      (elapsed>=REMOTE_CLICK_MS+REMOTE_CLICK_GAP_MS && elapsed<2*REMOTE_CLICK_MS+REMOTE_CLICK_GAP_MS);
     if(elapsed>=2*REMOTE_CLICK_MS+REMOTE_CLICK_GAP_MS)remote_gesture=0;
    } else {
     key_down=elapsed<REMOTE_CLICK_MS;
     if(!key_down)remote_gesture=0;
    }
    if(remote_gesture==RUNTIME_REMOTE_KEY_LONG_PRESS && !key_down)remote_gesture=0;
   }
  }
  /* On older Runtime APIs, preserve USB host availability without dimming. */
  RuntimePowerReading power={0};
  int power_known=api->power_read && api->power_read(&power,sizeof(power))==0;
  int powered=power_known && (power.flags&RUNTIME_POWER_USB);
  int usb_inserted=power_known && usb_power_seen && powered && !usb_was_powered;
  if(power_known){usb_power_seen=1;usb_was_powered=powered;}
  if(power_known && (power.flags&RUNTIME_POWER_USB_HOST) && !auto_backlight_can_blank())last_activity=sampled_at;
  if(power_known && !powered)charging_dismissed=0;
  if(charging_view && power_known && !powered) {
   charging_view=0;focus_page(api,page);
   spectrum_display_show(api,page);
  }
  if(charging_wait_release) {
   if(key_down)goto poll_services;
   charging_wait_release=0;
  }
  if(!screen_off && charging_view) {
   if(key_down) {
    charging_view=0;charging_dismissed=charging_wait_release=1;reset_runtime_keys=1;
    holding=long_press=pending_click=combo=double_click=recent_click=0;
    focus_page(api,page);spectrum_display_show(api,page);last_activity=sampled_at;
    goto poll_services;
   }
   if(preferences.idle_timeout_s && (uint32_t)(sampled_at-last_activity)>=preferences.idle_timeout_s*1000U)goto idle_standby;
   goto poll_services;
  }
  /* A page-switch press still belongs to navigation until the key is released. */
  if(!screen_off && !remote_standby && !usb_remote_session && !charging_dismissed && powered && (power.flags&RUNTIME_POWER_CHARGING) &&
     page!=3 && page!=6 && page!=APP_PAGE_FLASH && page!=APP_PAGE_IR && !ble_console_connected() && !wifi_setup_is_active(api) &&
     !spectrum_display_is_held() && api->display_draw && (api->capabilities&RUNTIME_CAP_DISPLAY) &&
     !key_down) {
   charging_view=charging_first=1;holding=long_press=pending_click=combo=double_click=recent_click=0;
   focus_page(api,0);last_activity=sampled_at;goto poll_services;
  }
  if(usb_remote_session) {
   if(power_known && (power.flags&RUNTIME_POWER_SERIAL_RX))usb_remote_last_rx=sampled_at;
   if(!powered || (power_known && !(power.flags&RUNTIME_POWER_USB_HOST)) ||
      (uint32_t)(sampled_at-usb_remote_last_rx)>=REMOTE_SESSION_TIMEOUT_MS) {
    usb_remote_session=0;
   }
  }
  int wireless_now=wifi_setup_has_client(api) || ble_console_connected();
  int remote_client=wireless_now || usb_remote_session;
  if(!remote_client)remote_sync_enabled=0;
  else if(wireless_now && !remote_sync_enabled && !remote_standby) {
   /* Device-side safeguard: blank screen and pause local page updates whenever
    * a Wi-Fi/BLE host connects without enabling page sync. USB enters remote
    * standby explicitly via RUNTIME_REMOTE_STANDBY so charging/probing never
    * blanks the screen. */
   remote_standby=1;remote_notice=0;remote_standby_wireless=1;
   spectrum_hold_cancel();
   if(charging_view)charging_dismissed=1;
   charging_view=0;
   holding=long_press=pending_click=combo=double_click=recent_click=0;
   focus_page(api,0);
   page_demand(api,3,0,1);
   if(!screen_off)(void)auto_backlight_screen_off(api);
   screen_off=1;
   last_activity=sampled_at;
   goto poll_services;
  }
  if(remote_standby) {
   if(remote_client)remote_standby_wireless=1;
   else if(remote_standby_wireless) {
    remote_standby=remote_notice=remote_standby_wireless=0;
    if(screen_off){auto_backlight_screen_on(api);screen_off=0;}
    holding=long_press=pending_click=combo=double_click=recent_click=0;
    focus_page(api,page);
    if(page==3 || page==6)enter_connection_page(api,page);
    else spectrum_display_show(api,page);
    last_activity=sampled_at;
    goto poll_services;
   }
   /* VBUS insertion wakes the notice without revoking the BLE/Wi-Fi host.
    * Track only valid readings: a failed read is not an unplug event. */
   if(usb_inserted) {
    if(screen_off)auto_backlight_screen_on(api);
    screen_off=0;remote_notice=1;remote_notice_at=sampled_at;
    remote_notice_draw(api,wifi_setup_has_client(api),ble_console_connected());
   }
   if(screen_off) {
    if(!key_down)holding=0;
    else if(!holding) {
     auto_backlight_screen_on(api);
     screen_off=0;
     remote_notice=1;
     remote_notice_at=sampled_at;
     remote_notice_draw(api,wifi_setup_has_client(api),ble_console_connected());
     holding=long_press=1;reset_runtime_keys=1;
     last_activity=sampled_at;
    }
    last_activity=sampled_at;
    goto poll_services;
   }
   if(remote_notice) {
    if(key_down) {
     remote_notice_at=sampled_at;
     last_activity=sampled_at;
     if(!holding){holding=1;long_press=0;pressed_at=sampled_at;}
     if(!long_press && (has_runtime_keys?key_event.gesture==RUNTIME_KEY_LONG:(uint32_t)(sampled_at-pressed_at)>=PAGE_LONG_PRESS_MS)) {
      long_press=1;
      if(has_remote_key)(void)api->take_remote_key(RUNTIME_REMOTE_REVOKE_BIT);
      remote_revoke_pulse=1;
      wifi_setup_shutdown(api);
      ble_console_shutdown(api);
      usb_remote_session=0;
      remote_standby=remote_notice=remote_standby_wireless=remote_sync_enabled=screen_off=0;
      holding=long_press=pending_click=combo=double_click=recent_click=0;
      focus_page(api,page);
      if(page==3 || page==6)enter_connection_page(api,page);
      else spectrum_display_show(api,page);
      while(api->key_pressed() && !api->should_stop())api->sleep_ms(20);
      last_activity=api->millis();
      continue;
     }
     api->sleep_ms(20);
     continue;
    }
    if(holding) {
     if(!long_press && (has_runtime_keys?(key_event.gesture==RUNTIME_KEY_CLICK):(uint32_t)(sampled_at-pressed_at)>=30U)) {
      (void)auto_backlight_screen_off(api);
      screen_off=1;remote_notice=0;holding=0;
      goto poll_services;
     }
     holding=0;
    }
    if((uint32_t)(sampled_at-remote_notice_at)>=REMOTE_NOTICE_TIMEOUT_MS) {
     (void)auto_backlight_screen_off(api);
     screen_off=1;remote_notice=0;
    }
    last_activity=sampled_at;
    goto poll_services;
   }
  }
  if(screen_off) {
   if(usb_inserted) {
    auto_backlight_screen_on(api);
    screen_off=0;
   }
   if(!key_down)holding=0;
   else if(!holding) {
    auto_backlight_screen_on(api);
    screen_off=0;
    holding=long_press=1;reset_runtime_keys=1;
    last_activity=sampled_at;
   }
   /* Leaving USB power restores the active screen and restarts idle timing. */
   if(screen_off && power_known && !powered) {
    auto_backlight_screen_on(api);
    screen_off=0;
   }
   last_activity=sampled_at;
   goto poll_services;
  }
  if(has_runtime_keys) {
   /* Runtime recognizes gestures independently of all page/radio work.
    * Only page-specific actions run here on the App task. */
   switch(key_event.gesture) {
   case RUNTIME_KEY_PRESS:
    holding=1;long_press=0;
    if(page==0 && !(key_event.flags&RUNTIME_KEY_COMBO))spectrum_hold_begin(key_event.at);
    break;
   case RUNTIME_KEY_RELEASE:
    holding=0;
    if(page==0 && !(key_event.flags&RUNTIME_KEY_VALID))spectrum_hold_abort_pending();
    break;
   case RUNTIME_KEY_LONG:case RUNTIME_KEY_STANDBY:
    combo=key_event.gesture==RUNTIME_KEY_STANDBY;
    goto recognized_long_press;
   case RUNTIME_KEY_TRIPLE: {
    unsigned previous=app_previous_page(api,&preferences,page);
    navigate_page(api,page,previous,has_sleep_state);page=previous;
    break;
   }
   case RUNTIME_KEY_CLICK:case RUNTIME_KEY_DOUBLE:
    pending_click=key_event.gesture==RUNTIME_KEY_DOUBLE?2:1;
    goto recognized_click;
   default:break;
   }
   goto after_key_actions;
  }
  if(key_down) {
   last_activity=sampled_at;
   if(!holding) {
    holding=1;long_press=0;pressed_at=sampled_at;
    /* pending_click counts releases (1/2); a third release navigates back.
     * Standby also remembers a single click after it has settled. */
    double_click=(uint32_t)(sampled_at-released_at)<=(page==9?GLASS_DOUBLE_CLICK_GAP_MS:MULTI_CLICK_GAP_MS)?
     (pending_click?pending_click:(page==9?recent_click:0)):0;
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
recognized_long_press:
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
     unsigned next=app_next_page(api,&preferences,page);
     navigate_page(api,page,next,has_sleep_state);
     page=next;
    }
   }
   if(has_runtime_keys)goto after_key_actions;
   api->sleep_ms(page==9?5:20);
   continue;
  }
  if(holding) {
   last_activity=sampled_at;
   if(!long_press && (uint32_t)(sampled_at-pressed_at)>=(page==9?20U:30U)) {
    if(double_click==2) {
     unsigned previous=app_previous_page(api,&preferences,page);
     navigate_page(api,page,previous,has_sleep_state);
     page=previous;
     pending_click=recent_click=0;
    } else if(double_click) {
     /* Reserve the next click window before running destructive double actions. */
     pending_click=2;recent_click=1;released_at=sampled_at;
    }
    else if(page==9) {
     /* Immediate release feedback; a later second click still restarts. */
     recent_click=1;released_at=sampled_at;pending_click=0;
     spectrum_display_toggle_hold(api);
    } else {pending_click=recent_click=1;released_at=sampled_at;}
   } else if(!long_press && combo) {
    /* A bounced second press does not consume the first valid click. */
    pending_click=double_click==2?2:(page==9?0:double_click);recent_click=1;
   } else if(!long_press && page==0 && !pending_click) {
    spectrum_hold_abort_pending();
   }
  }
  holding=0;
  if(pending_click && (uint32_t)(sampled_at-released_at)>(page==9?GLASS_DOUBLE_CLICK_GAP_MS:MULTI_CLICK_GAP_MS)) {
recognized_click:;
   int settled=pending_click;
   pending_click=0;
   if(settled==2) {
     if(page==6 && connection_ha) {
      ha_console_toggle(api,connection_state);
     } else if(page==3) {
      wifi_setup_connect_saved(api);
     } else if(page==9 || page==APP_PAGE_FLASH || page==APP_PAGE_BLUE_LIGHT) {
      spectrum_display_glass_reference(api);
     } else if(page==8) {
      if(api->version>=0x10036 && api->recorder_control){plant_recording=1;goto start_recording;}
     } else if(page==0 && spectrum_display_is_held()) {
      if(preferences.double_click_record && api->recorder_control){ble_recording=0;goto start_recording;}
     } else {
      spectrum_hold_cancel();
     }
   } else if(page==3 || page==6)switch_connection_tab(api,&page);
   else spectrum_display_toggle_hold(api);
  }
after_key_actions:
  if(wifi_setup_is_active(api) || ble_console_connected() || page==APP_PAGE_FLASH)last_activity=sampled_at;
  /* A one-shot update BLE return must time out even when the
   * normal user idle preference is disabled or shorter than five minutes. */
  uint32_t idle_timeout_ms=update_resume?300000U:preferences.idle_timeout_s*1000U;
  if(idle_timeout_ms && (uint32_t)(sampled_at-last_activity)>=idle_timeout_ms) {
idle_standby:
   if(has_remote_key)(void)api->take_remote_key(0);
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
  if(has_runtime_keys && (key_event.flags&RUNTIME_KEY_MORE))continue;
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
  ble_recording=ble_console_take_recorder_start(api);
  if((ble_recording || wifi_setup_take_recorder_start()) && api->recorder_control) {
start_recording:
   if(has_remote_key)(void)api->take_remote_key(0);
   spectrum_hold_cancel();wifi_setup_suspend(api);ble_console_shutdown(api);
   RuntimeRecorderRequest request={.op=plant_recording?RECORDER_PLANT_RUN:RECORDER_RUN};RuntimeRecorderResponse response={0};
   int32_t result=api->recorder_control(&request,sizeof(request),&response,sizeof(response));
   if(result<0) {static const char error[]="low-power recording failed";api->log(error,sizeof(error)-1);}
   if(api->should_stop())break;
   if(plant_recording) {
    plant_recording=0;page=8;screen_off=0;holding=long_press=pending_click=combo=double_click=recent_click=0;
    focus_page(api,page);wifi_setup_init(api);spectrum_display_show(api,page);
    auto_backlight_init(api);last_activity=api->millis();
    while(api->key_pressed() && !api->should_stop())api->sleep_ms(20);
    continue;
   }
   if(ble_recording) {
    page=6;screen_off=0;holding=long_press=pending_click=combo=double_click=recent_click=0;
    focus_page(api,page);wifi_setup_init(api);enter_connection_page(api,page);
    auto_backlight_init(api);last_activity=api->millis();
    while(api->key_pressed() && !api->should_stop())api->sleep_ms(20);
    continue;
   }
   /* Recording owns the display and radios until it returns. */
   page=app_page_visible(api,&preferences,0)?0:3;screen_off=0;holding=long_press=pending_click=combo=double_click=recent_click=0;
   focus_page(api,page);
   if(has_sleep_state && api->save_sleep_state)api->save_sleep_state(page);
   wifi_setup_init(api);
   if(page==3)enter_connection_page(api,page);else spectrum_display_show(api,page);
   auto_backlight_init(api);
   while(api->key_pressed() && !api->should_stop())api->sleep_ms(20);
   last_activity=api->millis();
  }
  ble_console_poll(api);
  if(page==6 && connection_ha && !screen_off && !remote_standby)ha_console_poll(api,connection_state);
  if(!screen_off && !remote_standby)status_bar_poll(api);
  /* Plant rendering must not hide the next physical press while a click
   * sequence is settling. Telemetry callbacks also draw, so defer both. */
  if(!remote_standby && page!=3 && page!=6 && !(page==8 && pending_click)) {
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
