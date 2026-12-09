#include "auto_backlight.h"
#include <stddef.h>
#include "app_preferences.h"

/* Linear interpolation in millilux / PWM permille. Keep dark rooms readable. */
static uint32_t brightness(uint32_t millilux)
{
 static const uint32_t lux[]={0,10000,100000,500000,2000000,10000000};
 static const uint16_t pwm[]={40,60,125,250,500,1000};
 for(unsigned i=1;i<sizeof(lux)/sizeof(lux[0]);i++)
  if(millilux<lux[i])
   return pwm[i-1]+(millilux-lux[i-1])*(pwm[i]-pwm[i-1])/(lux[i]-lux[i-1]);
 return 1000;
}
static uint32_t current,target,last_step,last_poll;
static int enabled;
int auto_backlight_can_blank(void) {return enabled;}
int auto_backlight_screen_off(const RuntimeApi *api)
{
 if(!enabled)return 0;
 /* Fade gives immediate feedback that the standby gesture was accepted. */
 for(unsigned step=1;step<=10;step++) {
  if(api->should_stop())return 0;
  unsigned remaining=10-step;
  if(api->display_set_backlight(current*remaining*remaining/100)!=DISPLAY_OK) {
   (void)api->display_set_backlight(current);
   return 0;
  }
  api->sleep_ms(25);
 }
 return 1;
}
void auto_backlight_screen_on(const RuntimeApi *api)
{
 (void)api->display_set_backlight(current);
}
void auto_backlight_init(const RuntimeApi *api)
{
 enabled=api->version>=0x1000c &&
  api->size>=offsetof(RuntimeApi,display_set_backlight)+sizeof(api->display_set_backlight) &&
  api->display_set_backlight && api->sensor_cached && api->millis;
 RuntimeSettings preferences=app_preferences(api);
 current=target=preferences.backlight_auto?125:preferences.manual_permille;
 if(enabled) {
  last_step=last_poll=api->millis();
  if(!api->should_stop()) (void)api->display_set_backlight(current);
 }
}
void auto_backlight_poll(const RuntimeApi *api)
{
 if(!enabled || api->should_stop())return;
 uint32_t now=api->millis();
 RuntimeSettings preferences=app_preferences(api);
 if(!preferences.backlight_auto) {
  target=preferences.manual_permille;
  if(current!=target && api->display_set_backlight(target)==DISPLAY_OK)current=target;
  last_step=last_poll=now;return;
 }
 if((uint32_t)(now-last_poll)>=200) {
  last_poll=now;
  /* Without LTR390, use calibrated illuminance from the spectral cache. */
  uint32_t kind=runtime_has_uv(api)?RUNTIME_SENSOR_ILLUMINANCE:RUNTIME_SENSOR_COLOR;
  if(kind==RUNTIME_SENSOR_COLOR && !(api->capabilities&RUNTIME_CAP_SPECTRAL))return;
  RuntimeSensorReading frame;
  int32_t e=api->sensor_cached(kind,&frame,sizeof(frame));
  if(e==RUNTIME_SENSOR_STOPPED || api->should_stop())return;
  if(!e && frame.sensor==kind && frame.count>=1 &&
     !(frame.flags&RUNTIME_SENSOR_SATURATED) && (uint32_t)(now-frame.timestamp_ms)<=3000) {
   uint32_t lux=kind==RUNTIME_SENSOR_ILLUMINANCE?frame.values[0]:
    frame.count>=13 && frame.values[12]?frame.values[11]:UINT32_MAX;
   if(lux==UINT32_MAX)target=current;
   else {
    uint32_t next=brightness(lux);
    uint32_t delta=next>target?next-target:target-next;
    /* Hysteresis suppresses small sensor fluctuations; 2% PWM floor. */
    if(delta>=20)target=next;
   }
  } else target=current; /* Freeze on stale, saturated or failed measurement. */
 }
 if((uint32_t)(now-last_step)<50 || current==target)return;
 last_step=now;
 /* At most 1% PWM per 50ms, with no waits in the UI/key loop. */
 uint32_t next=current<target?current+(target-current>10?10:target-current):
  current-(current-target>10?10:current-target);
 if(api->display_set_backlight(next)==DISPLAY_OK)current=next;
}
