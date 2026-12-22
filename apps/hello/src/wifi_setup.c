#include "recorder_start.h"
#include "wifi_setup.h"
#include "wifi_portal.h"
#include "wifi_setup_config.h"
#include "wifi_setup_qr.h"
#include <string.h>
#include <stddef.h>
#include "display_layout.h"
#include "connection_ui.h"
#include "status_bar.h"
#include "app_preferences.h"
#define NO_SOCKET 0xffffffffU
#define WEB_ACTIVITY_MS 15000U
#define AP_NAME WIFI_SETUP_AP_NAME
#define AP_KEY WIFI_SETUP_AP_KEY
enum {SETUP_READY,SETUP_CONNECTING,SETUP_CONNECTED,SETUP_FAILED,SETUP_UNSAVED};
static int web_qr,qr_drawn=-1;
static int icon_visible;
static uint32_t icon_at;
static int visible,opened,target,pending_connect,save_needed,state,dirty,restore_pending,scan_active;
static int restore_requested;
static uint32_t scan_at,last_web;
static int web_active;
_Alignas(4) static char json_bytes[6144];
static const char *response_type="text/html; charset=utf-8";
static uint32_t listener=NO_SOCKET,client=NO_SOCKET,received,last_status,attempt_at,client_at;
static char request_bytes[2049],response_header[192];
static const char *response_body;
static uint32_t header_length,body_length,sent;
static int sending;
static int connect_requested;
static int recorder_requested,recorder_ready;
static uint32_t recorder_ready_at,service_now;
int wifi_setup_take_recorder_start(void)
{
 if(!recorder_ready || (uint32_t)(service_now-recorder_ready_at)<250U)return 0;
 recorder_ready=0;return 1;
}
static RuntimeWifiRequest credentials;
static uint8_t station_ip[4];
static int32_t failure_reason;
static uint32_t length(const char *s) {uint32_t n=0;while(s[n])n++;return n;}
static char *text(char *p,const char *s) {while(*s)*p++=*s++;return p;}
static char *number(char *p,uint32_t n)
{char digits[10];unsigned count=0;do {digits[count++]=(char)('0'+n%10);n/=10;}while(n);while(count)*p++=digits[--count];return p;}
static int supported(const RuntimeApi *a)
{return a->version>=0x1000a && a->size>=sizeof(*a) && a->wifi_control && a->net_control;}
static int wifi(const RuntimeApi *a,RuntimeWifiRequest *r,RuntimeWifiResponse *out)
{return a->wifi_control(r,sizeof(*r),out,sizeof(*out));}
static int net(const RuntimeApi *a,RuntimeNetRequest *r,RuntimeNetResponse *out)
{return a->net_control(r,sizeof(*r),out,sizeof(*out));}
static void close_socket(const RuntimeApi *a,uint32_t *slot)
{
 if(*slot!=NO_SOCKET) {
  RuntimeNetRequest r={.op=W_NET_CLOSE,.socket=*slot};RuntimeNetResponse out;(void)net(a,&r,&out);*slot=NO_SOCKET;
 }
}
static void close_client(const RuntimeApi *a)
{
 if(connect_requested) {
  connect_requested=0;memset(&credentials,0,sizeof(credentials));
 }
 recorder_requested=restore_requested=0;
 close_socket(a,&client);received=sent=0;sending=0;response_body=0;
 memset(request_bytes,0,sizeof(request_bytes));
}
static void close_wifi(const RuntimeApi *a)
{
 close_client(a);close_socket(a,&listener);
 if(opened) {RuntimeWifiRequest r={.op=W_WIFI_CLOSE};RuntimeWifiResponse out;(void)wifi(a,&r,&out);}
 opened=target=pending_connect=save_needed=restore_pending=scan_active=web_qr=restore_requested=web_active=0;memset(&credentials,0,sizeof(credentials));
}
static void rect(const RuntimeApi *a,int x,int y,unsigned w,unsigned h,uint16_t color)
{
 RuntimeDisplayDraw d={.op=DISPLAY_FILL_RECT,.x=x,.y=y,.color=color,.data.rect={w,h}};
 (void)a->display_draw(&d,sizeof(d));
}
static void label(const RuntimeApi *a,int x,int y,const char *s,unsigned scale,uint16_t color)
{
 (void)ui_connection_draw(a,x,y,s,scale,color,0);
}
/* Compact status overlay beside the battery; no radio/status API calls. */
static void draw_wifi_icon(const RuntimeApi *a,int force)
{
 if(!a->display_draw || !(a->capabilities&RUNTIME_CAP_DISPLAY) || a->should_stop())return;
 uint32_t now=a->millis();
 if(!force && opened==icon_visible && ((uint32_t)(now-icon_at)<250 && icon_at!=0))return;
 status_bar_wifi(a,opened,state==SETUP_CONNECTED || state==SETUP_UNSAVED);
 icon_visible=opened;icon_at=now;
}
static void draw_setup_qr(const RuntimeApi *a)
{
 /* Integer 2px modules and four-module quiet zone. No heap/framebuffer. */
 enum {SCALE=2,QUIET=4,SIDE=(WIFI_SETUP_QR_MODULES+QUIET*2)*SCALE};
 uint16_t row[SIDE];
 unsigned modules=web_qr?WIFI_SETUP_WEB_QR_MODULES:WIFI_SETUP_QR_MODULES;
 unsigned offset=(SIDE-modules*SCALE)/2;
 const uint8_t *matrix=web_qr?&wifi_setup_web_qr[0][0]:&wifi_setup_qr[0][0];
 unsigned stride=(modules+7)/8;
 for(unsigned y=0;y<SIDE;y++) {
  if(a->should_stop())return;
  for(unsigned x=0;x<SIDE;x++) {
   int mx=((int)x-(int)offset)/SCALE,my=((int)y-(int)offset)/SCALE;
   int dark=x>=offset && y>=offset && mx>=0 && my>=0 && mx<(int)modules && my<(int)modules &&
    (matrix[my*stride+mx/8]&(1U<<(7-mx%8)));
   row[x]=dark?0:0xffff;
  }
  RuntimeDisplayDraw d={.op=DISPLAY_BITMAP,.x=234,.y=(int16_t)(44+y),
   .data.bitmap={row,SIDE,SIDE,1,SIDE}};
  if(a->display_draw(&d,sizeof(d)))return;
 }
}
static void render(const RuntimeApi *a,int full)
{
 if(!visible || !a->display_draw || !a->display_fill || !(a->capabilities&RUNTIME_CAP_DISPLAY) || a->should_stop())return;
 if(full) {
  (void)a->display_fill(0);
  connection_tabs(a,0);
  label(a,12,46,"1 JOIN  " AP_NAME,1,0x6eff);
  label(a,12,64,"  KEY   " AP_KEY,1,0x9cf3);
  label(a,12,86,"2 OPEN IN BROWSER",1,0x9cf3);
  label(a,12,102,"http://192.168.4.1",1,0xffff);
  qr_drawn=-1;
  connection_battery(a);
 }
 draw_wifi_icon(a,1);
 if(qr_drawn!=web_qr) {
  draw_setup_qr(a);rect(a,234,120,74,12,0);
  label(a,234,120,web_qr?"SCAN OPEN":"SCAN JOIN",1,0x9cf3);qr_drawn=web_qr;
 }
 rect(a,12,126,218,25,0);
 const char *message=state==SETUP_READY?"3 Enter network on your phone":
  state==SETUP_CONNECTING?"3 Connecting...":state==SETUP_CONNECTED?"3 CONNECTED / SAVED":
  state==SETUP_UNSAVED?"3 Connected / save failed":
  !opened?"3 Setup unavailable - reopen":"3 Failed - retry in browser";
 label(a,12,126,message,1,state==SETUP_FAILED || state==SETUP_UNSAVED?0xfd20:0x6eff);
 char line[48],*p=line;
 if(state==SETUP_CONNECTED || state==SETUP_UNSAVED) {
  p=text(p,"IP ");for(unsigned i=0;i<4;i++) {if(i)*p++='.';p=number(p,station_ip[i]);}
 } else if(state==SETUP_FAILED) {
  p=text(p,"Reason ");if(failure_reason<0) {*p++='-';p=number(p,0U-(uint32_t)failure_reason);}else p=number(p,failure_reason);
 } else p=text(p,"DBL CLICK: saved Wi-Fi");
 *p=0;label(a,12,140,line,1,0x9cf3);dirty=0;
}
static void restore(const RuntimeApi *a)
{
 RuntimeWifiRequest r={.op=W_WIFI_RESTORE_NETWORK};RuntimeWifiResponse out;
 int rc=wifi(a,&r,&out);
 target=rc==0;state=target?SETUP_CONNECTING:SETUP_FAILED;failure_reason=rc;dirty=1;attempt_at=a->millis();
}
void wifi_setup_init(const RuntimeApi *a)
{
 /* Startup and standby recovery leave the radio off until page entry. */
 if(supported(a))close_wifi(a);
 visible=0;state=SETUP_READY;web_qr=0;qr_drawn=-1;
}
static void schedule_saved_network(const RuntimeApi *a)
{
 if(state!=SETUP_READY && state!=SETUP_FAILED)return;
 RuntimeWifiRequest request={.op=W_WIFI_SAVED_LIST};
 RuntimeWifiResponse out={0};
 if(!wifi(a,&request,&out) && out.ssid_len)restore_pending=1;
}
void wifi_setup_enter(const RuntimeApi *a)
{
 int entering=!visible;
 visible=1;dirty=1;qr_drawn=-1;
 if(opened) {
  if(entering)schedule_saved_network(a);
  render(a,1);return;
 }
 state=SETUP_READY;web_qr=0;
 if(!supported(a)) {state=SETUP_FAILED;failure_reason=WIRELESS_INVALID;render(a,1);return;}
 close_wifi(a);
 RuntimeWifiRequest r={.op=W_WIFI_OPEN,.mode=W_WIFI_MODE_APSTA,.auth=1,.max_clients=2,.channel=1,
  .ssid_len=sizeof(AP_NAME)-1,.password_len=sizeof(AP_KEY)-1};RuntimeWifiResponse out;
 memcpy(r.ssid,AP_NAME,sizeof(AP_NAME)-1);memcpy(r.password,AP_KEY,sizeof(AP_KEY)-1);
 int rc=wifi(a,&r,&out);
 if(rc)goto fail;
 opened=1;
 RuntimeNetRequest nr={.op=W_NET_OPEN,.type=1};RuntimeNetResponse no;
 rc=net(a,&nr,&no);if(rc)goto fail;listener=no.socket;
 nr=(RuntimeNetRequest){.op=W_NET_SET_OPTION,.socket=listener,.type=1,.value=1};
 rc=net(a,&nr,&no);if(rc)goto fail;
 const uint16_t http_port=80;
 nr=(RuntimeNetRequest){.op=W_NET_BIND,.socket=listener,.port=http_port};
 rc=net(a,&nr,&no);if(rc)goto fail;
 nr.op=W_NET_LISTEN;rc=net(a,&nr,&no);if(rc)goto fail;
 r=(RuntimeWifiRequest){.op=W_WIFI_DISCOVERY,.value=http_port};
 (void)wifi(a,&r,&out);
 scan_active=restore_pending=0;
 schedule_saved_network(a);
 last_status=a->millis()-250;render(a,1);return;
fail:
 close_wifi(a);state=SETUP_FAILED;failure_reason=rc;render(a,1);
}
void wifi_setup_connect_saved(const RuntimeApi *a)
{
 if(!opened || !visible || !supported(a) || connect_requested || state==SETUP_CONNECTING ||
    state==SETUP_CONNECTED || state==SETUP_UNSAVED)return;
 /* A manual retry can stop an in-progress portal scan. */
 if(scan_active) {
  RuntimeWifiRequest r={.op=W_WIFI_SCAN_STOP};RuntimeWifiResponse out;
  if(!wifi(a,&r,&out))scan_active=0;
 }
 restore_pending=1;
}
void wifi_setup_reconnect_saved(const RuntimeApi *a)
{
 if(!opened || !visible || !supported(a) || connect_requested)return;
 RuntimeWifiRequest r={.op=W_WIFI_DISCONNECT};RuntimeWifiResponse out={0};
 (void)wifi(a,&r,&out);
 state=SETUP_READY;
 target=pending_connect=save_needed=0;
 memset(&credentials,0,sizeof(credentials));
 wifi_setup_connect_saved(a);
}
static int recent_web_activity(uint32_t now)
{
 return web_active && (uint32_t)(now-last_web)<WEB_ACTIVITY_MS;
}
void wifi_setup_leave(const RuntimeApi *a)
{
 visible=0;
 if(!supported(a))return;
 if(!opened)return;
 RuntimeWifiRequest r={.op=W_WIFI_AP_CLIENTS};RuntimeWifiResponse out={0};
 int rc=wifi(a,&r,&out);
 /* Query at the transition rather than relying on the last UI poll. */
 if(rc==0 || rc==WIRELESS_LIMIT) {
  web_qr=out.clients>0;
  if(!web_qr) {
   r.op=W_WIFI_STATUS;
   if(!wifi(a,&r,&out) && (!out.has_ip || !recent_web_activity(a->millis())))close_wifi(a);
  }
 }
}
void wifi_setup_suspend(const RuntimeApi *a)
{if(supported(a))close_wifi(a);visible=0;}
void wifi_setup_shutdown(const RuntimeApi *a) {wifi_setup_suspend(a);}
static void reply_bytes(int code,const char *body,uint32_t size,const char *type,int gzip)
{
 response_body=body;body_length=size;response_type=type;
 char *p=text(response_header,"HTTP/1.1 ");p=number(p,(uint32_t)code);
 p=text(p,code==200?" OK\r\n":code==202?" Accepted\r\n":" Error\r\n");
 p=text(p,"Content-Type: ");p=text(p,response_type);
 if(gzip)p=text(p,"\r\nContent-Encoding: gzip");
 p=text(p,"\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Length: ");
 p=number(p,body_length);p=text(p,"\r\n\r\n");header_length=(uint32_t)(p-response_header);sent=0;sending=1;
 memset(request_bytes,0,sizeof(request_bytes));received=0;
}
static void reply_typed(int code,const char *body,const char *type)
{reply_bytes(code,body,length(body),type,0);}
typedef struct {char *p,*end;int valid;} Json;
static void jtext(Json *j,const char *s)
{while(*s) {if(j->p>=j->end) {j->valid=0;return;}*j->p++=*s++;}}
static void jnumber(Json *j,uint32_t n)
{char bytes[12],*p=number(bytes,n);*p=0;jtext(j,bytes);}
static void jsigned(Json *j,int32_t n)
{if(n<0){jtext(j,"-");jnumber(j,0U-(uint32_t)n);}else jnumber(j,(uint32_t)n);}
static void jstring(Json *j,const uint8_t *s,uint32_t n)
{
 static const char hex[]="0123456789abcdef";jtext(j,"\"");
 for(uint32_t i=0;i<n;i++) {
  char bytes[7]={0};unsigned c=s[i];
  if(c=='"' || c=='\\') {bytes[0]='\\';bytes[1]=(char)c;}
  else if(c<32 || c==127) {bytes[0]='\\';bytes[1]='u';bytes[2]=bytes[3]='0';bytes[4]=hex[c>>4];bytes[5]=hex[c&15];}
  else bytes[0]=(char)c;
  jtext(j,bytes);
 }
 jtext(j,"\"");
}
static void network_json(const RuntimeApi *a,Json *j)
{
 RuntimeWifiRequest r={.op=W_WIFI_STATUS};RuntimeWifiResponse out={0};int rc=wifi(a,&r,&out);
 jtext(j,"{\"state\":");jnumber(j,state);jtext(j,",\"reason\":");jsigned(j,failure_reason);
 jtext(j,",\"connected\":");jtext(j,!rc&&out.connected?"true":"false");
 jtext(j,",\"ssid\":");jstring(j,out.ssid,out.ssid_len>32?32:out.ssid_len);
 jtext(j,",\"mac\":\"");
 static const char digits[]="0123456789abcdef";
 for(unsigned i=0;i<6;i++){char byte[3]={digits[out.mac[i]>>4],digits[out.mac[i]&15],0};if(i)jtext(j,":");jtext(j,byte);}
 jtext(j,"\",\"ip\":");
 if(!rc && out.has_ip) {
  jtext(j,"\"");for(unsigned i=0;i<4;i++){if(i)jtext(j,".");jnumber(j,out.ip[i]);}jtext(j,"\"");
 } else jtext(j,"null");
 jtext(j,"}");
}
static void finish_json(Json *j,int code)
{
 if(!j->valid) {reply_typed(500,"{\"message\":\"Device response exceeded buffer\"}","application/json");return;}
 *j->p=0;reply_typed(code,json_bytes,"application/json; charset=utf-8");
}
static void live_json(const RuntimeApi *a,int status_only)
{
 Json j={json_bytes,json_bytes+sizeof(json_bytes)-1,1};
 if(status_only) {network_json(a,&j);finish_json(&j,200);return;}
 if(a->version>=0x1002c && a->size>=offsetof(RuntimeApi,sensor_demand)+sizeof(a->sensor_demand) && a->sensor_demand)
  a->sensor_demand(SENSOR_NEED_SPECTRUM|SENSOR_NEED_UV|SENSOR_NEED_ALS|SENSOR_NEED_FLICKER|SENSOR_NEED_PLANT,1);
 RuntimeSensorReading frames[6]={{0}};int errors[6];
 uint32_t kinds[6];unsigned count=0;
 int has_uv=runtime_has_uv(a);
 for(uint32_t kind=1;kind<=6;kind++) {
  if(!has_uv && (kind==RUNTIME_SENSOR_UV || kind==RUNTIME_SENSOR_ALS || kind==RUNTIME_SENSOR_ILLUMINANCE))continue;
  kinds[count++]=kind;
  RuntimeSensorReading *f=&frames[kind-1];
  errors[kind-1]=a->sensor_cached?a->sensor_cached(kind,f,sizeof(*f)):RUNTIME_SENSOR_UNAVAILABLE;
  if(!errors[kind-1] && f->count>18)errors[kind-1]=RUNTIME_SENSOR_INVALID;
 }
 jtext(&j,"{\"device_ms\":");jnumber(&j,a->millis());
 jtext(&j,",\"has_uv\":");jtext(&j,has_uv?"true":"false");jtext(&j,",\"frames\":[");
 for(unsigned i=0;i<count;i++) {
  uint32_t kind=kinds[i];
  if(i)jtext(&j,",");
  RuntimeSensorReading f=frames[kind-1];int rc=errors[kind-1];
  jtext(&j,"{\"kind\":");jnumber(&j,kind);jtext(&j,",\"error\":");jsigned(&j,rc);
  if(!rc) {
   jtext(&j,",\"timestamp_ms\":");jnumber(&j,f.timestamp_ms);jtext(&j,",\"integration_us\":");jnumber(&j,f.integration_us);
   jtext(&j,",\"gain_milli\":");jnumber(&j,f.gain_milli);jtext(&j,",\"flags\":");jnumber(&j,f.flags);
   jtext(&j,",\"values\":[");for(uint32_t i=0;i<f.count;i++){if(i)jtext(&j,",");jnumber(&j,f.values[i]);}jtext(&j,"]");
  }
  jtext(&j,"}");
 }
 RuntimePowerReading power={0};int rc=a->power_read?a->power_read(&power,sizeof(power)):RUNTIME_SENSOR_UNAVAILABLE;
 jtext(&j,"],\"relative_spectrum\":");
 RuntimeSpectrum spectrum={0};
 int coherent=!errors[0] && !(frames[0].flags&RUNTIME_SENSOR_SATURATED) &&
  a->version>=0x1001f && a->size>=offsetof(RuntimeApi,spectrum_cached)+sizeof(a->spectrum_cached) &&
  a->spectrum_cached && !a->spectrum_cached(&spectrum,sizeof(spectrum)) && spectrum.valid &&
  spectrum.timestamp_ms==frames[0].timestamp_ms;
 if(coherent) {
  jtext(&j,"{\"calibration_id\":");jnumber(&j,spectrum.calibration_id);
  jtext(&j,",\"model_id\":");jnumber(&j,spectrum.model_id);
  jtext(&j,",\"timestamp_ms\":");jnumber(&j,spectrum.timestamp_ms);
  jtext(&j,",\"start_nm\":380,\"step_nm\":1,\"values\":[");
  for(unsigned i=0;i<RUNTIME_SPECTRUM_POINTS;i++){if(i)jtext(&j,",");jnumber(&j,spectrum.values[i]);}
  jtext(&j,"]}");
 } else jtext(&j,"null");
 jtext(&j,",\"plant\":");
 RuntimePlant plant={0};
 if(a->version>=0x10021 && a->size>=offsetof(RuntimeApi,plant_cached)+sizeof(a->plant_cached) &&
    a->plant_cached && !a->plant_cached(&plant,sizeof(plant)) && (plant.valid&RUNTIME_PLANT_ABSOLUTE)) {
  jtext(&j,"{\"timestamp_ms\":");jnumber(&j,plant.spectrum.timestamp_ms);
  jtext(&j,",\"ppfd_milli\":");jnumber(&j,plant.ppfd_milli);
  jtext(&j,",\"calibration_id\":");jnumber(&j,plant.spectrum.calibration_id);
  jtext(&j,",\"model_id\":");jnumber(&j,plant.spectrum.model_id);
  jtext(&j,"}");
 } else jtext(&j,"null");
 jtext(&j,",\"power\":{\"error\":");jsigned(&j,rc);
 if(!rc) {jtext(&j,",\"battery_mv\":");jnumber(&j,power.battery_mv);jtext(&j,",\"percentage\":");jnumber(&j,power.percentage);jtext(&j,",\"flags\":");jnumber(&j,power.flags);}
 jtext(&j,"},\"network\":");network_json(a,&j);jtext(&j,"}");finish_json(&j,200);
}
static void saved_json(const RuntimeApi *a)
{
 Json j={json_bytes,json_bytes+sizeof(json_bytes)-1,1};
 RuntimeWifiRequest r={.op=W_WIFI_SAVED_LIST};RuntimeWifiResponse out={0};
 jtext(&j,"{\"networks\":[");
 for(unsigned i=0;i<W_WIFI_SAVED_MAX;i++) {
  r.index=i;int rc=wifi(a,&r,&out);
  if(rc==WIRELESS_AGAIN)break;
  if(rc){reply_typed(503,"{\"message\":\"无法读取已保存网络\"}","application/json");return;}
  if(i)jtext(&j,",");
  jstring(&j,out.ssid,out.ssid_len>32?32:out.ssid_len);
 }
 jtext(&j,"]}");finish_json(&j,200);
}
static void scan_json(const RuntimeApi *a)
{
 RuntimeWifiRequest r={.op=W_WIFI_STATUS};RuntimeWifiResponse out={0};int rc=wifi(a,&r,&out);
 if(!rc && out.scanning){reply_typed(200,"{\"scanning\":true,\"networks\":[]}","application/json");return;}
 Json j={json_bytes,json_bytes+sizeof(json_bytes)-1,1};r.op=W_WIFI_SCAN_RESULT;r.index=0;rc=wifi(a,&r,&out);
 jtext(&j,"{\"scanning\":false,\"error\":");jtext(&j,rc?"true":"false");jtext(&j,",\"total\":");jnumber(&j,out.scan_count);jtext(&j,",\"networks\":[");
 uint32_t count=rc?0:out.scan_stored;if(count>16)count=16;
 for(uint32_t i=0;i<count;i++) {
  r.index=i;if(i && wifi(a,&r,&out))break;
  if(i)jtext(&j,",");
  jtext(&j,"{\"ssid\":");jstring(&j,out.ssid,out.ssid_len>32?32:out.ssid_len);
  jtext(&j,",\"rssi_dbm\":");jsigned(&j,out.rssi_dbm);jtext(&j,",\"channel\":");jnumber(&j,out.channel);
  jtext(&j,",\"auth\":");jnumber(&j,out.auth);jtext(&j,"}");
 }
 jtext(&j,"]}");finish_json(&j,200);
}
static uint32_t decimal(const uint8_t *s,uint32_t n)
{uint32_t v=0;for(uint32_t i=0;i<n;i++)v=v*10+s[i]-'0';return v;}
static void recorder_json(const RuntimeApi *a,int route,const uint8_t *s,uint32_t sn,const uint8_t *p,uint32_t pn)
{
 if(a->version<0x10017 || a->size<offsetof(RuntimeApi,recorder_control)+sizeof(a->recorder_control) || !a->recorder_control) {
  reply_typed(503,"{\"message\":\"请升级 Runtime\"}","application/json");return;
 }
 RuntimeRecorderRequest r={.op=route==10?RECORDER_CONFIGURE:route==11?RECORDER_READ:RECORDER_STATUS};
 if(route==10){r.interval_s=decimal(s,sn);r.flush_samples=decimal(p,pn);}
 if(route==11){r.batch=decimal(s,sn);r.row=decimal(p,pn);}
 RuntimeRecorderResponse out={0};int e=a->recorder_control(&r,sizeof(r),&out,sizeof(out));
 if(e){reply_typed(400,"{\"message\":\"记录操作失败：检查参数或 Flash 可用空间\"}","application/json");return;}
 Json j={json_bytes,json_bytes+sizeof(json_bytes)-1,1};
 jtext(&j,"{\"interval_s\":");jnumber(&j,out.interval_s);
 jtext(&j,",\"flush_samples\":");jnumber(&j,out.flush_samples);
 jtext(&j,",\"records\":");jnumber(&j,out.records);
 jtext(&j,",\"capacity\":");jnumber(&j,out.capacity);
 jtext(&j,",\"pending\":");jnumber(&j,out.pending);
 jtext(&j,",\"last_error\":");jsigned(&j,out.last_error);
 jtext(&j,",\"flash_bytes\":");jnumber(&j,out.flash_bytes);
 jtext(&j,",\"retention_seconds\":");jnumber(&j,out.retention_seconds);
 jtext(&j,",\"next_batch\":");jnumber(&j,out.next_batch);
 jtext(&j,",\"next_row\":");jnumber(&j,out.next_row);
 jtext(&j,",\"done\":");jnumber(&j,out.done);
 if(route==11) {
  RuntimeRecorderBatchInfo *info=&out.batch_info;
  jtext(&j,",\"batch_info\":{\"boot_id\":");jnumber(&j,info->boot_id);
  jtext(&j,",\"first_slot_ms\":");jnumber(&j,info->first_slot_ms);
  jtext(&j,",\"interval_s\":");jnumber(&j,info->interval_s);
  jtext(&j,",\"gain_milli\":");jnumber(&j,info->gain_milli);
  jtext(&j,",\"integration_us\":");jnumber(&j,info->integration_us);jtext(&j,"}");
  jtext(&j,",\"channels\":[");
  for(unsigned row=0;row<out.read_count;row++) {
   if(row)jtext(&j,",");
   jtext(&j,"[");
   for(unsigned i=0;i<18;i++){if(i)jtext(&j,",");jnumber(&j,out.read_records[row].channels[i]);}
   jtext(&j,"]");
  }
  jtext(&j,"]");
 }
 jtext(&j,"}");finish_json(&j,200);
}
static void spectrum_peak_json(const RuntimeApi *a,uint8_t enabled)
{
 if(app_spectrum_peak_preference(a,enabled)<0)
  reply_typed(500,"{\"message\":\"设置未保存，请重试\"}","application/json");
 else reply_typed(200,enabled?"{\"spectrum_peak\":1}":"{\"spectrum_peak\":0}","application/json");
}
static void flash_page_json(const RuntimeApi *a,uint8_t enabled)
{
 if(app_flash_page_preference(a,enabled?SETTINGS_FLASH_PAGE_SHOW:SETTINGS_FLASH_PAGE_HIDE)<0)
  reply_typed(500,"{\"message\":\"设置未保存，请重试\"}","application/json");
 else reply_typed(200,enabled?"{\"flash_page\":1}":"{\"flash_page\":0}","application/json");
}
static void settings_json(const RuntimeApi *a,int route,const uint8_t *s,const uint8_t *p,uint32_t pn)
{
 if(!app_preferences_supported(a)){reply_typed(503,"{\"message\":\"请升级配套 Runtime 后配置\"}","application/json");return;}
 RuntimeSettings settings;
 if(route==13){
  memcpy(&settings,s,32);
  memcpy((uint8_t *)&settings+32,p,sizeof(settings)-32);
  if(settings.show_chromaticity==UINT32_MAX || settings.show_debug==UINT32_MAX || settings.hidden_pages==UINT32_MAX ||
     settings.boot_confirm==UINT32_MAX || settings.page_order[8]==UINT32_MAX){
   RuntimeSettings current;
   if(a->settings_control(SETTINGS_READ,&current,sizeof(current))){
    reply_typed(500,"{\"message\":\"设置未保存，请重试\"}","application/json");return;
   }
   if(settings.show_chromaticity==UINT32_MAX)settings.show_chromaticity=current.show_chromaticity;
   if(settings.show_debug==UINT32_MAX)settings.show_debug=current.show_debug;
   if(settings.boot_confirm==UINT32_MAX)settings.boot_confirm=current.boot_confirm;
   if(settings.hidden_pages==UINT32_MAX)settings.hidden_pages=current.hidden_pages;
   if(settings.page_order[8]==UINT32_MAX){
    uint32_t merged[SETTINGS_PAGE_COUNT];
    unsigned legacy_slot=0;
    for(unsigned i=0;i<SETTINGS_PAGE_COUNT;i++){
     unsigned page=current.page_order[i];
     merged[i]=page<SETTINGS_LEGACY_PAGE_COUNT?settings.page_order[legacy_slot++]:page;
    }
    memcpy(settings.page_order,merged,sizeof(merged));
   }
  }
 }
 const unsigned settings_tail=sizeof(settings)-32;
 int32_t ir_page=app_ir_preference(a,-1);
 int write_ir=route==13 && pn>settings_tail && p[settings_tail]!=UINT8_MAX;
 int write_layout=route==13 && pn==settings_tail+4;
 int32_t layout=app_page_layout(a,SETTINGS_PAGE_LAYOUT_READ,0);
 int32_t blue_hidden=app_blue_page_supported(a)?app_blue_page_hidden(a):-1;
 int32_t flash_page=app_flash_page_preference(a,SETTINGS_FLASH_PAGE_READ);
 unsigned analysis=write_layout?p[settings_tail+3]:0;
 if(write_layout && (layout<0 || ((analysis&1) && blue_hidden<0) || ((analysis&2) && flash_page<0))){
  reply_typed(503,"{\"message\":\"页面设置不可用\"}","application/json");return;
 }
 if(write_ir && ir_page<0){
  reply_typed(503,"{\"message\":\"红外页面设置不可用\"}","application/json");return;
 }
 int e=a->settings_control(route==13?SETTINGS_WRITE:route==14?SETTINGS_RESET:SETTINGS_READ,&settings,sizeof(settings));
 if(e){reply_typed(500,"{\"message\":\"设置未保存，请重试\"}","application/json");return;}
 if(ir_page>=0 && (route==14 || write_ir)) {
  ir_page=app_ir_preference(a,route==14?IR_PAGE_DEFAULT:p[settings_tail]);
  if(ir_page<0){reply_typed(500,"{\"message\":\"红外页面设置未保存，请重试\"}","application/json");return;}
 }
 if(write_layout){
  uint32_t next_layout=p[settings_tail+1]|((uint32_t)p[settings_tail+2]<<8);
  if((blue_hidden>=0 && (unsigned)!blue_hidden!=(analysis&1) &&
      a->settings_control(analysis&1?SETTINGS_BLUE_PAGE_SHOW:SETTINGS_BLUE_PAGE_HIDE,NULL,0)<0) ||
     (flash_page>=0 && flash_page!=(int32_t)((analysis>>1)&1) &&
      app_flash_page_preference(a,analysis&2?SETTINGS_FLASH_PAGE_SHOW:SETTINGS_FLASH_PAGE_HIDE)<0) ||
     app_page_layout(a,SETTINGS_PAGE_LAYOUT_WRITE,next_layout)<0){
   reply_typed(500,"{\"message\":\"设置未保存，请重试\"}","application/json");return;
  }
 }
 Json j={json_bytes,json_bytes+sizeof(json_bytes)-1,1};
 jtext(&j,"{\"version\":");jnumber(&j,settings.version);jtext(&j,",\"has_uv\":");jtext(&j,runtime_has_uv(a)?"true":"false");
 jtext(&j,",\"battery_percent\":");jnumber(&j,settings.battery_percent);
 int32_t spectrum_peak=app_spectrum_peak_preference(a,route==14?0:-1);
 if(route==14 && spectrum_peak<0){
  reply_typed(500,"{\"message\":\"设置未保存，请重试\"}","application/json");return;
 }
 if(route==14 && app_blue_page_hidden(a)==1 &&
    a->settings_control(SETTINGS_BLUE_PAGE_SHOW,NULL,0)<0){
  reply_typed(500,"{\"message\":\"设置未保存，请重试\"}","application/json");return;
 }
 flash_page=app_flash_page_preference(a,SETTINGS_FLASH_PAGE_READ);
 if(route==14 && flash_page==1){
  flash_page=app_flash_page_preference(a,SETTINGS_FLASH_PAGE_HIDE);
  if(flash_page<0){reply_typed(500,"{\"message\":\"设置未保存，请重试\"}","application/json");return;}
 }
 if(flash_page>=0){jtext(&j,",\"flash_page\":");jnumber(&j,flash_page);}
 jtext(&j,",\"blue_percent\":");jnumber(&j,settings.blue_percent);
 jtext(&j,",\"spectrum_peak\":");jnumber(&j,spectrum_peak==1);
 jtext(&j,",\"backlight_auto\":");jnumber(&j,settings.backlight_auto);
 jtext(&j,",\"manual_permille\":");jnumber(&j,settings.manual_permille);
 jtext(&j,",\"idle_timeout_s\":");jnumber(&j,settings.idle_timeout_s);
 jtext(&j,",\"start_page\":");jnumber(&j,settings.start_page);
 layout=app_page_layout(a,SETTINGS_PAGE_LAYOUT_READ,0);
 if(layout>=0){
  unsigned order[SETTINGS_ALL_PAGE_COUNT];
  app_page_order(&settings,ir_page,layout,order);
  jtext(&j,",\"page_rotation\":[");
  for(unsigned i=0;i<SETTINGS_ALL_PAGE_COUNT;i++){if(i)jtext(&j,",");jnumber(&j,order[i]);}
  jtext(&j,"],\"has_plant\":");jtext(&j,a->plant_focus && a->plant_cached?"true":"false");
  jtext(&j,",\"startup_page\":");jnumber(&j,app_start_page(a,&settings));
  if(app_blue_page_supported(a)){
   jtext(&j,",\"blue_page\":");jnumber(&j,app_blue_page_hidden(a)==0);
  }
 }
 jtext(&j,",\"double_click_record\":");jnumber(&j,settings.double_click_record);
 jtext(&j,",\"hold_window_ms\":");jnumber(&j,settings.hold_window_ms);
 jtext(&j,",\"language\":");jnumber(&j,settings.language);
 jtext(&j,",\"ra_source\":");jnumber(&j,settings.ra_source);
 jtext(&j,",\"show_chromaticity\":");jnumber(&j,settings.show_chromaticity);
 jtext(&j,",\"show_debug\":");jnumber(&j,settings.show_debug);
 jtext(&j,",\"boot_confirm\":");jnumber(&j,settings.boot_confirm);
 jtext(&j,",\"hidden_pages\":");jnumber(&j,settings.hidden_pages);
 if(ir_page>=0){jtext(&j,",\"ir_page\":");jnumber(&j,(uint32_t)ir_page);}
 jtext(&j,",\"page_order\":[");
 for(unsigned i=0;i<SETTINGS_PAGE_COUNT;i++){if(i)jtext(&j,",");jnumber(&j,settings.page_order[i]);}
 jtext(&j,"]}");finish_json(&j,200);
}
static void handle_request(const RuntimeApi *a)
{
 uint8_t ssid[32]={0},password[WIFI_PORTAL_FORM_TAIL]={0};uint32_t sn=0,pn=0;
 int parsed=wifi_portal_parse(request_bytes,received,ssid,&sn,password,&pn);
 if(parsed==0 && received<2048)return;
 if(parsed==1)reply_typed(200,wifi_portal_page,"text/html; charset=utf-8");
 else if(parsed==7)reply_bytes(200,wifi_portal_css,wifi_portal_css_size,"text/css; charset=utf-8",1);
 else if(parsed==8)reply_bytes(200,wifi_portal_js,wifi_portal_js_size,"text/javascript; charset=utf-8",1);
 else if(parsed==5 || parsed==6)live_json(a,parsed==6);
 else if(parsed>=9 && parsed<=11)recorder_json(a,parsed,ssid,sn,password,pn);
 else if(parsed==16)spectrum_peak_json(a,ssid[0]);
 else if(parsed==18)flash_page_json(a,ssid[0]);
 else if(parsed==19)saved_json(a);
 else if(parsed==20) {
  RuntimeWifiRequest r={.op=W_WIFI_SAVED_DELETE,.ssid_len=sn};RuntimeWifiResponse out={0};
  memcpy(r.ssid,ssid,sn);
  int rc=wifi(a,&r,&out);
  if(rc)reply_typed(409,"{\"message\":\"删除失败，请稍后重试\"}","application/json");
  else saved_json(a);
 }
 else if(parsed==21) {
  if(state==SETUP_CONNECTING || state==SETUP_CONNECTED || state==SETUP_UNSAVED)
   reply_typed(409,"{\"message\":\"设备已连接或正在连接\"}","application/json");
  else {
   if(scan_active) {
    RuntimeWifiRequest r={.op=W_WIFI_SCAN_STOP};RuntimeWifiResponse out;
    if(!wifi(a,&r,&out))scan_active=0;
   }
   restore_requested=1;
   reply_typed(202,"{\"message\":\"正在连接已保存网络\"}","application/json");
  }
 }
 else if(parsed==17) {
  uint32_t length=0,status=7;
  uint8_t args[RUNTIME_COMMAND_MAX];
  for(unsigned i=1;i<sn;i++)args[i-1]=i<32?ssid[i]:password[i-32];
  if(a->query_read)
   status=a->query_read(ssid[0],args,sn-1,json_bytes+4,sizeof(json_bytes)-4,&length);
  memset(args,0,sizeof(args));
  json_bytes[0]=3;json_bytes[1]=(char)ssid[0];json_bytes[2]=(char)status;json_bytes[3]=0;
  /* A completed synchronous exposure may take longer than the request
   * receive deadline. Give the already prepared reply a fresh send window. */
  client_at=a->millis();
  reply_bytes(200,json_bytes,length+4,"application/octet-stream",0);
 }
 else if(parsed>=12 && parsed<=14)settings_json(a,parsed,ssid,password,pn);
 else if(parsed==15) {
  if(recorder_ready){reply_typed(409,"{\"message\":\"自动监测已排队启动\"}","application/json");return;}
  const int check=recorder_start_check(a);
  if(check==2)reply_typed(503,"{\"message\":\"请升级 Runtime\"}","application/json");
  else if(check==4)reply_typed(409,"{\"message\":\"请使用电池供电并拔除 Type-C 后再启动自动监测\"}","application/json");
  else if(check)reply_typed(409,"{\"message\":\"记录区不可用，请先检查记录状态\"}","application/json");
  else {recorder_requested=1;reply_typed(202,"{\"message\":\"即将熄屏启动自动监测，热点会断开；按键或接入 Type-C 退出\"}","application/json");}
 }
 else if(parsed==3)scan_json(a);
 else if(parsed==4) {
  RuntimeWifiRequest r={.op=W_WIFI_STATUS};RuntimeWifiResponse out={0};(void)wifi(a,&r,&out);
  int rc=0;
  if(state==SETUP_CONNECTING)rc=WIRELESS_BUSY;
  else if(!out.scanning) {r=(RuntimeWifiRequest){.op=W_WIFI_SCAN_START,.hidden=1};rc=wifi(a,&r,&out);if(!rc){scan_active=1;scan_at=a->millis();}}
  reply_typed(rc?409:202,rc?"{\"message\":\"正在连接网络，请稍后扫描；也可手动填写\"}":"{\"scanning\":true}","application/json; charset=utf-8");
 }
 else if(parsed==2) {
  RuntimeWifiRequest check={.op=W_WIFI_SAVED_CHECK,.ssid_len=sn};RuntimeWifiResponse checked={0};
  memcpy(check.ssid,ssid,sn);
  int capacity=wifi(a,&check,&checked);
  if(capacity==WIRELESS_LIMIT)
   reply_typed(409,"{\"message\":\"已保存 3 个网络，请先删除一个\"}","application/json");
  else if(capacity)
   reply_typed(503,"{\"message\":\"无法读取已保存网络\"}","application/json");
  else if(state==SETUP_CONNECTING && save_needed)
   reply_typed(409,"{\"message\":\"正在连接，请稍候\"}","application/json; charset=utf-8");
  else {
   memset(&credentials,0,sizeof(credentials));credentials.op=W_WIFI_CONNECT;
   memcpy(credentials.ssid,ssid,sn);credentials.ssid_len=sn;memcpy(credentials.password,password,pn);credentials.password_len=pn;
   connect_requested=1;
   reply_typed(202,"{\"message\":\"已提交，正在连接；取得 IP 后自动保存\"}","application/json; charset=utf-8");
  }
 } else reply_typed(parsed<0?-parsed:413,"{\"message\":\"请求无效：SSID 1–32 字节，密码为空或 8–63 个 ASCII 字符\"}","application/json; charset=utf-8");
 memset(password,0,sizeof(password));
}
static void serve(const RuntimeApi *a)
{
 if(listener==NO_SOCKET)return;
 RuntimeNetRequest r={0};RuntimeNetResponse out;
 if(client==NO_SOCKET) {
  r.op=W_NET_ACCEPT;r.socket=listener;
  if(!net(a,&r,&out)) {last_web=client_at=a->millis();web_active=1;client=out.socket;received=sent=0;sending=0;}
  return;
 }
 if((uint32_t)(a->millis()-client_at)>=5000) {close_client(a);return;}
 r.socket=client;
 if(sending) {
  r.op=W_NET_SEND;
  const char *source;uint32_t size;
  if(sent<header_length) {source=response_header+sent;size=header_length-sent;}
  else {source=response_body+sent-header_length;size=body_length-(sent-header_length);}
  if(size>sizeof(r.data))size=sizeof(r.data);
  r.length=size;memcpy(r.data,source,size);
  int rc=net(a,&r,&out);
  if(rc==WIRELESS_AGAIN)return;
  if(rc || !out.length || out.length>size) {close_client(a);return;}
  sent+=out.length;
  if(sent==header_length+body_length){
   int start_connect=connect_requested;
   connect_requested=0;
   if(recorder_requested){recorder_ready=1;recorder_ready_at=a->millis();}
   if(restore_requested){restore_requested=0;restore_pending=1;}
   close_client(a);
   if(start_connect) {
    RuntimeWifiRequest wr={.op=W_WIFI_SCAN_STOP};RuntimeWifiResponse wo;
    (void)wifi(a,&wr,&wo);wr.op=W_WIFI_DISCONNECT;(void)wifi(a,&wr,&wo);
    scan_active=restore_pending=0;
    pending_connect=target=save_needed=1;state=SETUP_CONNECTING;attempt_at=a->millis();dirty=1;
   }
  }
 } else {
  r.op=W_NET_RECEIVE;r.length=2048-received;if(r.length>512)r.length=512;
  int rc=net(a,&r,&out);if(rc==WIRELESS_AGAIN)return;
  if(rc || !out.length || out.length>r.length) {close_client(a);return;}
  memcpy(request_bytes+received,out.data,out.length);received+=out.length;request_bytes[received]=0;
  handle_request(a);
 }
}
void wifi_setup_poll(const RuntimeApi *a)
{
 service_now=a->millis();
 static uint32_t battery_at;
 if(visible && (uint32_t)(service_now-battery_at)>=1000) {connection_battery(a);battery_at=service_now;}
 draw_wifi_icon(a,0);
 if(!opened || !supported(a) || a->should_stop())return;
 serve(a);
 /* Keep the radio state intact while the acknowledgement is partially sent. */
 if(connect_requested || restore_requested)return;
 uint32_t now=a->millis();
 if((uint32_t)(now-last_status)>=250) {
  last_status=now;
  if(!recent_web_activity(now))web_active=0;
  int ap_clients=-1;
  {
   RuntimeWifiRequest clients={.op=W_WIFI_AP_CLIENTS};RuntimeWifiResponse response={0};
   int rc=wifi(a,&clients,&response);
   if(rc==0 || rc==WIRELESS_LIMIT) {
    int next=response.clients>0;
    ap_clients=next;
    if(next!=web_qr){web_qr=next;dirty=1;}
   }
  }
  RuntimeWifiRequest r={.op=W_WIFI_STATUS};RuntimeWifiResponse out;
  if(!wifi(a,&r,&out)) {
   if(!visible && !ap_clients && (!out.has_ip || !web_active)) {close_wifi(a);return;}
   if(scan_active && (!out.scanning || (uint32_t)(now-scan_at)>=8000)) {
    if(out.scanning){r.op=W_WIFI_SCAN_STOP;(void)wifi(a,&r,&out);}
    scan_active=0;
   }
   if(restore_pending && !scan_active && !out.scanning && !out.connected) {restore_pending=0;restore(a);return;}
   if(target && !pending_connect && out.has_ip) {
    if(memcmp(station_ip,out.ip,4)) {memcpy(station_ip,out.ip,4);dirty=1;}
    if(state!=SETUP_CONNECTED && state!=SETUP_UNSAVED) {
     state=SETUP_CONNECTED;
     if(save_needed) {r.op=W_WIFI_SAVE_NETWORK;if(wifi(a,&r,&out))state=SETUP_UNSAVED;save_needed=0;}
     dirty=1;
    }
   } else if(state==SETUP_CONNECTING && (uint32_t)(now-attempt_at)>=(save_needed?20000:30000)) {
    state=SETUP_FAILED;failure_reason=out.reason?out.reason:WIRELESS_AGAIN;dirty=1;
    r.op=W_WIFI_DISCONNECT;(void)wifi(a,&r,&out);target=pending_connect=save_needed=0;memset(&credentials,0,sizeof(credentials));
   } else if(pending_connect && !out.connected) {
    int rc=wifi(a,&credentials,&out);
    if(!rc) {pending_connect=0;memset(&credentials,0,sizeof(credentials));}
    else if(rc!=WIRELESS_BUSY) {target=pending_connect=save_needed=0;state=SETUP_FAILED;failure_reason=rc;dirty=1;memset(&credentials,0,sizeof(credentials));}
   } else if((state==SETUP_CONNECTED || state==SETUP_UNSAVED) && !out.connected) {state=SETUP_FAILED;failure_reason=out.reason;dirty=1;}
  }
 }
 if(dirty)render(a,0);
}

int wifi_setup_is_active(const RuntimeApi *a)
{
 /* Outside setup, keep polling until the radio has actually been closed. */
 return opened && (!visible || web_qr || recent_web_activity(a->millis()));
}
int wifi_setup_has_client(const RuntimeApi *a)
{
 return opened && web_active && (uint32_t)(a->millis()-last_web)<6000U;
}
void wifi_setup_clear_client(void)
{
 web_active=0;
}
