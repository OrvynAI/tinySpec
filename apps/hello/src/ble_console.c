#include "ble_console.h"
#include <string.h>
#include "connection_ui.h"
#include "status_bar.h"
#include "ble_management.h"
/* Management timing applies only while connected, telemetry only while advertising. */
static uint32_t management_start_at;
static int management_armed,management_start_pending;
enum {BLE_CLOSED,BLE_OPEN,BLE_OPEN_LIVE};
static int opened=BLE_CLOSED,visible,connected,drawn=-1;
static union {RuntimeFlickerWaveform waveform;uint32_t query[RUNTIME_QUERY_MAX/4];} snapshot;
static uint32_t query_size;
static unsigned query_op,query_token;
#define waveform snapshot.waveform
static int backlight_owned;
static void release_backlight(const RuntimeApi *a)
{
 if(backlight_owned && a->display_calibration_backlight &&
    a->display_calibration_backlight(65535)>=0)backlight_owned=0;
}
static int control(const RuntimeApi *a,RuntimeBleRequest *r,RuntimeBleResponse *s)
{return a->ble_control(r,sizeof(*r),s,sizeof(*s));}
static int command(const RuntimeApi *a,unsigned op)
{RuntimeBleRequest r={.op=op};RuntimeBleResponse s;return control(a,&r,&s);}
static void draw_icon(const RuntimeApi *a)
{
 if(!a->display_draw || !(a->capabilities&RUNTIME_CAP_DISPLAY) || a->should_stop())return;
 status_bar_bluetooth(a,opened,connected);
}
enum {PAGE_UNAVAILABLE,PAGE_READY,PAGE_CONNECTED,PAGE_STARTING};
static void draw_page(const RuntimeApi *a,int state)
{
 if(!visible || drawn==state || a->should_stop() || !a->display_draw)return;
 drawn=state;
 if(a->display_fill)(void)a->display_fill(0);
 connection_tabs(a,1);
 connection_rect(a,12,51,296,92,0x0841);
 connection_rect(a,12,51,3,92,state==PAGE_CONNECTED?STATUS_LINKED:STATUS_READY);
 connection_text(a,26,60,"tinySpec",2,0xffff);
 (void)status_icon_on(a,262,58,status_bluetooth_32,32,state==PAGE_CONNECTED?STATUS_LINKED:STATUS_READY,0x0841);
 connection_text(a,27,94,state==PAGE_CONNECTED?"CONNECTED":state==PAGE_READY?"READY TO CONNECT":state==PAGE_STARTING?"STARTING BLUETOOTH":"BLUETOOTH UNAVAILABLE",1,state==PAGE_CONNECTED?STATUS_LINKED:STATUS_READY);
 connection_text(a,27,115,state==PAGE_CONNECTED?"Live measurement link active":state==PAGE_READY?"Select tinySpec on your phone":state==PAGE_STARTING?"Switching from Wi-Fi":"Switch tabs to retry",1,0xbdf7);
 connection_text(a,27,130,"Bluetooth LE / wireless data",1,0x9cf3);
 connection_battery(a);draw_icon(a);
}
static void draw(const RuntimeApi *a)
{
 draw_page(a,opened?(connected?PAGE_CONNECTED:PAGE_READY):PAGE_UNAVAILABLE);
}
void ble_console_show_starting(const RuntimeApi *a)
{
 visible=1;
 draw_page(a,PAGE_STARTING);
}
void ble_console_shutdown(const RuntimeApi *a)
{
 release_backlight(a);
 if(opened && command(a,W_BLE_CLOSE))return; /* Keep ownership on teardown failure. */
 management_armed=management_start_pending=0;opened=connected=0;drawn=-1;query_size=0;memset(&waveform,0,sizeof(waveform));
}
static void append_bthome(const RuntimeApi *a,RuntimeBleRequest *r,uint32_t now)
{
 /* Service data for UUID FCD2, BTHome v2. Objects are ordered by ID. */
 uint8_t data[]={4,0x16,0xd2,0xfc,0x40,0,0,0,0,0,0};
 unsigned length=5;
 RuntimePowerReading power={0};
 if(a->power_read && !a->power_read(&power,sizeof(power)) &&
    (power.flags&RUNTIME_POWER_BATTERY_VALID) && power.percentage<=100) {
  data[length++]=0x01;
  data[length++]=power.percentage;
 }
 RuntimeSensorReading frame={0};
 uint32_t milli_lux=UINT32_MAX;
 if(a->sensor_cached && !a->sensor_cached(RUNTIME_SENSOR_COLOR,&frame,sizeof(frame)) &&
    frame.count>=13 && frame.values[12] && !(frame.flags&RUNTIME_SENSOR_SATURATED) &&
    (uint32_t)(now-frame.timestamp_ms)<=15000U)milli_lux=frame.values[11];
 if(milli_lux!=UINT32_MAX && milli_lux/10U<=0xffffffU) {
  uint32_t centi_lux=milli_lux/10U;
  data[length++]=0x05;
  data[length++]=centi_lux;
  data[length++]=centi_lux>>8;
  data[length++]=centi_lux>>16;
 }
 if(length==5)return;
 data[0]=length-1;
 memcpy(r->data+r->length,data,length);
 r->length+=length;
}
static int live_enabled(const RuntimeApi *a)
{
 /* Only used while disconnected, when the command snapshot is free. */
 uint32_t written=0;
 return a->query_read && !a->query_read(RUNTIME_COMMAND_HA_LIVE,NULL,0,snapshot.query,
                                      sizeof(snapshot.query),&written) &&
        written==1 && *(const uint8_t *)snapshot.query==1;
}
static int advertise(const RuntimeApi *a,int active,int live)
{
 RuntimeBleRequest r={.op=W_BLE_ADV_DATA,.length=13,
  .data={2,1,6,9,9,'t','i','n','y','S','p','e','c'}};
 if(live && a->millis)append_bthome(a,&r,a->millis());
 if(active) {
  int error=command(a,W_BLE_ADV_STOP);
  if(error)return error;
 }
 RuntimeBleResponse s;
 int e=control(a,&r,&s);
 if(e)return e;
 e=command(a,W_BLE_ADV_START);
 if(!e)opened=live?BLE_OPEN_LIVE:BLE_OPEN;
 return e;
}
void ble_console_enter(const RuntimeApi *a)
{
 visible=1;drawn=-1;
 if(!opened && a->ble_control && (a->capabilities&RUNTIME_CAP_BLE)) {
  RuntimeBleRequest r={.op=W_BLE_OPEN,.value=W_BLE_IO_NONE,.name="tinySpec"};RuntimeBleResponse s;
  if(!control(a,&r,&s)) {
   opened=BLE_OPEN;
   management_start_at=a->millis?a->millis()-5000U:0;
   if(advertise(a,0,live_enabled(a)))ble_console_shutdown(a);
  }
 }
 draw(a);
}
static int status(const RuntimeApi *a)
{
 RuntimeBleRequest r={.op=W_BLE_STATUS};RuntimeBleResponse s;
 int e=control(a,&r,&s);if(!e) {connected=s.connected;if(!connected){management_armed=management_start_pending=0;query_size=0;waveform.count=0;release_backlight(a);}}return e;
}
void ble_console_leave(const RuntimeApi *a)
{
 visible=0;
 if(opened && !status(a) && !connected)ble_console_shutdown(a);
}
int ble_console_connected(void) {return connected;}
static void put32(uint8_t *p,uint32_t value)
{for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(value>>(8*i));}
/* Request [3, seq, op, offsetLE16, token, optional command arguments].
 * An offset-zero request pins a snapshot until the last chunk or next snapshot. */
static void query_reply(const RuntimeApi *a,const RuntimeBleResponse *event)
{
 const uint8_t *p=event->data;
 RuntimeBleRequest response={.op=W_BLE_SERVER_VALUE,.length=12};RuntimeBleResponse ignored;
 memcpy(response.data,p,6);
 unsigned offset=p[3]|((unsigned)p[4]<<8),status=4;
 if(!offset) {
  waveform.count=0;query_size=0;query_token=p[5];query_op=p[2];
  if(p[5]!=p[1])status=4;
  else if(!a->query_read)status=7;
  else status=a->query_read(p[2],p+6,event->length-6,snapshot.query,sizeof(snapshot.query),&query_size);
 } else if(event->length==6 && query_op==p[2] && query_token==p[5] && offset<query_size)status=0;
 response.data[6]=status;
 if(!status) {
  unsigned count=query_size-offset;if(count>200)count=200;
  response.data[8]=query_size;response.data[9]=query_size>>8;
  memcpy(response.data+12,(const uint8_t *)snapshot.query+offset,count);
  response.length+=count;
 }
 (void)control(a,&response,&ignored);
}
static void reply(const RuntimeApi *a,const RuntimeBleResponse *event)
{
 if(event->length>=6 && event->length<=6+RUNTIME_COMMAND_MAX && event->data[0]==3) {query_reply(a,event);return;}
 if(event->length>=5 && event->data[0]==2) {
  RuntimeBleRequest response={.op=W_BLE_SERVER_VALUE,.length=8};RuntimeBleResponse ignored;
  memcpy(response.data,event->data,5);
  unsigned op=event->data[2],result=management_run(a,event,&response,visible);
  if(!result && op==8 && (!management_armed || management_start_pending))result=1;
  if(result)response.length=8;
  response.data[5]=(uint8_t)result;
  if(!control(a,&response,&ignored) && !result){
   if(op==7)management_armed=1;
   if(op==8){management_armed=0;management_start_pending=1;management_start_at=a->millis();}
  }
  return;
 }
 if(event->length!=5 || event->data[0]!=1)return;
 unsigned kind=event->data[2],offset=event->data[3]|(event->data[4]<<8);
 if(!offset && kind>=1 && kind<=7 && a->version>=0x1002c && a->size>=offsetof(RuntimeApi,sensor_demand)+sizeof(a->sensor_demand) && a->sensor_demand)
  a->sensor_demand(sensor_need_kind(kind==7?RUNTIME_SENSOR_FLICKER:kind),1);
 RuntimeBleRequest r={.op=W_BLE_SERVER_VALUE,.length=8};RuntimeBleResponse s;
 memcpy(r.data,event->data,5);int error=RUNTIME_SENSOR_INVALID;
 if((kind>=1 && kind<=6 && !offset) || (kind==8 && offset<=12)) {
  RuntimeSensorReading frame;
  error=kind==8?(a->sensor_fixed_gain?a->sensor_fixed_gain(offset,&frame,sizeof(frame)):RUNTIME_SENSOR_UNAVAILABLE):
                a->sensor_cached(kind,&frame,sizeof(frame));
  if(!error) {
   uint32_t words[24]={frame.sensor,frame.timestamp_ms,frame.integration_us,frame.gain_milli,frame.flags,frame.count};
   for(unsigned i=0;i<18;i++)words[6+i]=frame.values[i];
   for(unsigned i=0;i<24;i++)put32(r.data+8+4*i,words[i]);
   r.length=104;
  }
 } else if(kind==10 && (offset&255)<=12 && (offset>>8)<11) {
  RuntimeSensorReading frame;
  error=a->sensor_fixed_exposure?a->sensor_fixed_exposure(offset&255,offset>>8,&frame,sizeof(frame)):RUNTIME_SENSOR_UNAVAILABLE;
  if(!error) {
   uint32_t words[24]={frame.sensor,frame.timestamp_ms,frame.integration_us,frame.gain_milli,frame.flags,frame.count};
   for(unsigned i=0;i<18;i++)words[6+i]=frame.values[i];
   for(unsigned i=0;i<24;i++)put32(r.data+8+4*i,words[i]);
   r.length=104;
  }
 } else if(kind==9 && (offset<=1000 || offset>=65534)) {
  int32_t level=a->display_calibration_backlight?a->display_calibration_backlight(offset):DISPLAY_INVALID;
  error=level<0?level:0;
  if(!error) {
   if(offset<=1000)backlight_owned=1;
   else if(offset==65535)backlight_owned=0;
   put32(r.data+8,(uint32_t)level);r.length=12;
  }
 } else if(kind==7 && offset<512) {
  error=0;
  if(!offset){query_size=0;error=a->flicker_cached(&waveform,sizeof(waveform));}
  else if(query_size || !waveform.count)error=RUNTIME_SENSOR_BUSY;
  if(!error && offset>=waveform.count)error=RUNTIME_SENSOR_INVALID;
  if(!error) {
   unsigned count=waveform.count-offset;if(count>100)count=100;
   put32(r.data+8,waveform.summary.timestamp_ms);put32(r.data+12,waveform.count);
   for(unsigned i=0;i<count;i++) {unsigned v=waveform.samples[offset+i];r.data[16+2*i]=v;r.data[17+2*i]=v>>8;}
   r.length=16+2*count;
  }
 }
 r.data[5]=(uint8_t)(int8_t)error;
 (void)control(a,&r,&s);
}
void ble_console_poll(const RuntimeApi *a)
{
 static uint32_t ui_at;static int ui_seen;
 uint32_t now=a->millis?a->millis():0;
 if(!ui_seen || (uint32_t)(now-ui_at)>=250) {
  ui_seen=1;ui_at=now;draw_icon(a);if(visible)connection_battery(a);
 }
 if(!opened)return;
 /* Status is authoritative even when the bounded event queue overflowed. */
 if(status(a))return;
 if(!visible && !connected) {ble_console_shutdown(a);return;}
 for(unsigned i=0;i<8 && !a->should_stop();i++) {
  RuntimeBleRequest r={.op=W_BLE_EVENT};RuntimeBleResponse s;
  if(control(a,&r,&s))break;
  if(s.event==W_BLE_EV_SERVER_WRITE && connected)reply(a,&s);
 }
 if(visible && !connected) {
  int refresh=a->millis && (uint32_t)(now-management_start_at)>=5000U;
  if(refresh)management_start_at=now;
  RuntimeBleRequest r={.op=W_BLE_STATUS};RuntimeBleResponse s;
  if(!control(a,&r,&s) && !s.connected && (!s.advertising || refresh)) {
   int live=live_enabled(a);
   if(refresh && live && a->version>=0x1002c && a->size>=offsetof(RuntimeApi,sensor_demand)+sizeof(a->sensor_demand) &&
      a->sensor_demand)a->sensor_demand(SENSOR_NEED_SPECTRUM,1);
   if(!s.advertising || live || opened==BLE_OPEN_LIVE)(void)advertise(a,s.advertising,live);
  }
 }
 draw(a);
}

int ble_console_take_recorder_start(const RuntimeApi *a)
{
 if(!management_start_pending || (uint32_t)(a->millis()-management_start_at)<750U)return 0;
 management_start_pending=0;
 return visible && connected && recorder_start_check(a)==0;
}
