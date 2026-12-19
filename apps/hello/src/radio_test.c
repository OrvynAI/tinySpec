#include "radio_test.h"
#include <stddef.h>
static char *text(char *p,const char *s) {while(*s) *p++=*s++; return p;}
static char *number(char *p,int32_t value)
{
 uint32_t n=(uint32_t)value;
 if(value<0) {*p++='-';n=0U-n;}
 char digits[10]; unsigned count=0;
 do {digits[count++]=(char)('0'+n%10);n/=10;} while(n);
 while(count) *p++=digits[--count];
 return p;
}
static int controlled_scan(const RuntimeApi *api,uint32_t kind,RuntimeRadioScan *scan)
{
 scan->kind=kind;scan->count=0;scan->strongest_rssi_dbm=-127;
 if(kind==RUNTIME_RADIO_WIFI) {
  RuntimeWifiRequest r={.op=W_WIFI_OPEN,.mode=W_WIFI_MODE_STA};RuntimeWifiResponse response;
  int rc=api->wifi_control(&r,sizeof(r),&response,sizeof(response));if(rc) return rc;
  r.op=W_WIFI_SCAN_START;r.hidden=1;
  rc=api->wifi_control(&r,sizeof(r),&response,sizeof(response));
  if(!rc) {
   r.op=W_WIFI_SCAN_RESULT;uint32_t start=api->millis();
   do {
    if(api->should_stop()) {rc=WIRELESS_STOPPED;break;}
    rc=api->wifi_control(&r,sizeof(r),&response,sizeof(response));
    if(rc!=WIRELESS_AGAIN) break;
    api->sleep_ms(20);
   } while((uint32_t)(api->millis()-start)<6000);
   if(!rc) {scan->count=response.scan_count;if(scan->count) scan->strongest_rssi_dbm=response.rssi_dbm;}
  }
  r.op=W_WIFI_CLOSE;
  int closed=api->wifi_control(&r,sizeof(r),&response,sizeof(response));
  return rc?rc:closed;
 }
 RuntimeBleRequest r={.op=W_BLE_OPEN,.value=W_BLE_IO_NONE};RuntimeBleResponse response;
 int rc=api->ble_control(&r,sizeof(r),&response,sizeof(response));if(rc) return rc;
 r.op=W_BLE_SCAN_START;r.duration_ms=10000;
 rc=api->ble_control(&r,sizeof(r),&response,sizeof(response));
 if(!rc) {
  r.op=W_BLE_EVENT;uint32_t start=api->millis();int complete=0;
  while(!complete && (uint32_t)(api->millis()-start)<11000) {
   if(api->should_stop()) {rc=WIRELESS_STOPPED;break;}
   rc=api->ble_control(&r,sizeof(r),&response,sizeof(response));
   if(rc==WIRELESS_AGAIN) {rc=0;api->sleep_ms(20);continue;}
   if(rc) break;
   if(response.event==W_BLE_EV_SCAN) {
    scan->count++;
    if(response.rssi_dbm>scan->strongest_rssi_dbm) scan->strongest_rssi_dbm=response.rssi_dbm;
    /* A single advertisement proves reception; close cancels discovery. */
    complete=1;
   }
   if(response.event==W_BLE_EV_SCAN_DONE) {complete=1;if(response.status) rc=WIRELESS_ERROR;}
  }
  if(!complete && !rc) rc=WIRELESS_ERROR;
 }
 r.op=W_BLE_CLOSE;
 int closed=api->ble_control(&r,sizeof(r),&response,sizeof(response));
 return rc?rc:closed;
}
void radio_self_test(const RuntimeApi *api)
{
 for(uint32_t kind=RUNTIME_RADIO_WIFI;kind<=RUNTIME_RADIO_BLE;kind++) {
  if(api->should_stop()) return;
  const char *name=kind==RUNTIME_RADIO_WIFI?"Wi-Fi":"BLE";
  char bytes[128],*p=text(bytes,"hello ");p=text(p,name);p=text(p,": scanning");
  api->log(bytes,(uint32_t)(p-bytes));
  RuntimeRadioScan scan;
  int rc=(api->version>=0x00010009U && api->size>=offsetof(RuntimeApi,ble_control)+sizeof(api->ble_control) && api->wifi_control && api->ble_control)
   ?controlled_scan(api,kind,&scan):api->radio_scan(kind,&scan,sizeof(scan));
  if(rc==RUNTIME_RADIO_STOPPED) return;
  p=text(bytes,"hello ");p=text(p,name);p=text(p,": ");
  if(rc) {p=text(p,"ERROR (");p=number(p,rc);p=text(p,")");}
  else {
   p=text(p,scan.count?"PASS count=":"NO SIGNAL count=");p=number(p,(int32_t)scan.count);
   p=text(p," strongest=");p=number(p,scan.strongest_rssi_dbm);p=text(p," dBm");
  }
  api->log(bytes,(uint32_t)(p-bytes));
 }
}
