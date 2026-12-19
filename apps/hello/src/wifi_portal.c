#include "wifi_portal.h"
#include "runtime_ir.h"
#include "runtime_api.h"
_Static_assert(WIFI_PORTAL_FORM_TAIL>=64,"Wi-Fi credential buffer");
static int equal(const char *a,const char *b,unsigned n)
{for(unsigned i=0;i<n;i++)if(a[i]!=b[i])return 0;return 1;}
static int lower(int c) {return c>='A' && c<='Z'?c+32:c;}
static int header(const char *a,const char *b,unsigned n)
{for(unsigned i=0;i<n;i++)if(lower(a[i])!=lower(b[i]))return 0;return 1;}
static int hex(int c)
{if(c>='0' && c<='9')return c-'0';c=lower(c);return c>='a' && c<='f'?c-'a'+10:-1;}
static int decode(const char *s,unsigned n,uint8_t *out,unsigned capacity)
{
 unsigned used=0;
 for(unsigned i=0;i<n;i++) {
  int c=(uint8_t)s[i];if(c=='+')c=' ';
  else if(c=='%') {
   if(i+2>=n || hex(s[i+1])<0 || hex(s[i+2])<0)return -1;
   c=hex(s[i+1])*16+hex(s[i+2]);i+=2;
  }
  if(!c || used>=capacity)return -1;
  out[used++]=(uint8_t)c;
 }
 return (int)used;
}
static int settings_form(const char *s,unsigned n,RuntimeSettings *out,uint32_t *ir,uint32_t *layout,uint32_t *analysis)
{
 static const char *const names[]={"battery_percent","blue_percent","backlight_auto","manual_permille",
  "idle_timeout_s","start_page","double_click_record","hold_window_ms",
  "page_0","page_1","page_2","page_3","page_4","page_5","page_6","page_7","ra_source","language",
  "show_chromaticity","show_debug","hidden_pages","page_8","page_9","boot_confirm","ir_page","page_layout","analysis_pages"};
 enum { FIELD_COUNT=sizeof(names)/sizeof(names[0]) };
 uint32_t fields[FIELD_COUNT]={0};unsigned seen=0;
 for(unsigned at=0;at<n;) {
  unsigned eq=at;while(eq<n && s[eq]!='=' && s[eq]!='&')eq++;
  if(eq==n || s[eq]!='=')return 0;
  unsigned key=FIELD_COUNT;
  for(unsigned k=0;k<FIELD_COUNT;k++){unsigned len=0;while(names[k][len])len++;if(eq-at==len && equal(s+at,names[k],len))key=k;}
  if(key==FIELD_COUNT || (seen&(1U<<key)))return 0;
  seen|=1U<<key;at=eq+1;unsigned digits=0;
  while(at<n && s[at]!='&') {
   if(s[at]<'0' || s[at]>'9' || digits++>=7)return 0;
   fields[key]=fields[key]*10+(unsigned)(s[at++]-'0');
  }
  if(!digits)return 0;
  if(at<n && ++at==n)return 0;
 }
 if((seen&65535)!=65535)return 0;
 RuntimeSettings next={.version=SETTINGS_VERSION,.battery_percent=fields[0],.blue_percent=fields[1],
  .backlight_auto=fields[2],.manual_permille=fields[3],.idle_timeout_s=fields[4],
  .start_page=fields[5],.double_click_record=fields[6],.hold_window_ms=fields[7],.ra_source=fields[16],.language=fields[17],
  .show_chromaticity=fields[18],.show_debug=fields[19],.hidden_pages=fields[20],.boot_confirm=fields[23]};
 const unsigned extra_slots=(1U<<21)|(1U<<22);
 if((seen&extra_slots) && (seen&extra_slots)!=extra_slots)return 0;
 for(unsigned i=0;i<SETTINGS_LEGACY_PAGE_COUNT;i++)next.page_order[i]=fields[i+8];
 next.page_order[8]=fields[21];next.page_order[9]=fields[22];
 if(!(seen&extra_slots)){
  RuntimeSettings expanded=next;
  runtime_settings_expand_page_order(&expanded);
  if(!runtime_settings_valid(&expanded))return 0;
  /* An older client leaves the two new positions under device control. */
  next.page_order[8]=UINT32_MAX;
 }else if(!runtime_settings_valid(&next))return 0;
 /* Older clients omit these fields. Preserve their values on write. */
 if(!(seen&(1U<<18)))next.show_chromaticity=UINT32_MAX;
 if(!(seen&(1U<<19)))next.show_debug=UINT32_MAX;
 if(!(seen&(1U<<20)))next.hidden_pages=UINT32_MAX;
 if(!(seen&(1U<<23)))next.boot_confirm=UINT32_MAX;
 if((seen&(1U<<24)) && fields[24]>IR_PAGE_PREF_MAX)return 0;
 *ir=(seen&(1U<<24))?fields[24]+1:0;
 const unsigned layout_fields=(1U<<25)|(1U<<26);
 if((seen&layout_fields) && ((seen&layout_fields)!=layout_fields ||
    (seen&extra_slots)!=extra_slots || !settings_page_layout_valid(fields[25]) ||
    !(fields[25]&255) || fields[26]>3 || ((fields[25]>>8) && next.start_page!=8)))return 0;
 *layout=(seen&layout_fields)?fields[25]:0;
 *analysis=fields[26];
 *out=next;return 1;
}
int wifi_portal_parse(const char *s,uint32_t n,uint8_t ssid[32],uint32_t *sn,uint8_t password[WIFI_PORTAL_FORM_TAIL],uint32_t *pn)
{
 if(n>2048)return -413;
 unsigned first=0;
 while(first+1<n && !(s[first]=='\r' && s[first+1]=='\n'))first++;
 if(first+1>=n)return 0;
 int route=0;
 struct Route {const char *line;int result;};
 static const struct Route routes[]={
  {"GET / HTTP/1.",1},{"POST /connect HTTP/1.",2},
  {"GET /api/scan HTTP/1.",3},{"POST /api/scan HTTP/1.",4},
  {"GET /api/live HTTP/1.",5},{"GET /api/status HTTP/1.",6},
  {"GET /api/recorder HTTP/1.",9},{"POST /api/recorder/config HTTP/1.",10},
  {"POST /api/recorder/read HTTP/1.",11},{"GET /app.css HTTP/1.",7},{"GET /app.js HTTP/1.",8},
  {"GET /api/settings HTTP/1.",12},{"POST /api/settings HTTP/1.",13},
  {"POST /api/settings/reset HTTP/1.",14},{"POST /api/recorder/start HTTP/1.",15},
  {"POST /api/settings/spectrum-peak HTTP/1.",16},{"POST /api/query HTTP/1.",17},{"POST /api/settings/flash-page HTTP/1.",18},
  {"GET /api/wifi/saved HTTP/1.",19},{"POST /api/wifi/delete HTTP/1.",20},{"POST /api/wifi/restore HTTP/1.",21}
 };
 for(unsigned i=0;i<sizeof(routes)/sizeof(routes[0]);i++) {
  unsigned size=0;while(routes[i].line[size])size++;
  if(first==size+1 && equal(s,routes[i].line,size) && (s[first-1]=='0' || s[first-1]=='1'))route=routes[i].result;
 }
 if(!route)return -404;
 unsigned at=first+2,body=0,length=0;int length_seen=0,content_type=0;
 while(at+1<n) {
  unsigned end=at;while(end+1<n && !(s[end]=='\r' && s[end+1]=='\n'))end++;
  if(end+1>=n)return 0;
  if(end==at) {body=end+2;break;}
  if(end-at>=15 && header(s+at,"Content-Length:",15)) {
   if(length_seen++)return -400;
   unsigned i=at+15;while(i<end && (s[i]==' ' || s[i]=='\t'))i++;
   if(i==end)return -400;
   for(;i<end;i++) {if(s[i]<'0' || s[i]>'9' || length>1024)return -400;length=length*10+(unsigned)(s[i]-'0');}
   if(length>1024)return -413;
  }
  if(end-at>=14 && header(s+at,"Content-Type:",13)) {
   unsigned i=at+13;while(i<end && (s[i]==' ' || s[i]=='\t'))i++;
   unsigned form_len=33;
   if(end-i>=form_len && header(s+i,"application/x-www-form-urlencoded",form_len) && (end-i==form_len || s[i+form_len]==';'))content_type=1;
  }
  if(end-at>=18 && header(s+at,"Transfer-Encoding:",18))return -400;
  at=end+2;
 }
 if(!body)return 0;
 if(route==20) {
  if(!length_seen || !content_type || length<6 || length>101)return -400;
  if(n-body<length)return 0;
  if(!equal(s+body,"ssid=",5))return -400;
  int count=decode(s+body+5,length-5,ssid,32);
  if(count<=0)return -400;
  *sn=(unsigned)count;*pn=0;return route;
 }
 if(route==17) {
  if(!length_seen || length<1 || length>1+RUNTIME_COMMAND_MAX)return -400;
  if(n-body<length)return 0;
  for(unsigned i=0;i<length;i++) {
   if(i<32)ssid[i]=(uint8_t)s[body+i];else password[i-32]=(uint8_t)s[body+i];
  }
  *sn=length;*pn=0;return route;
 }
 if(route==16 || route==18) {
  if(!length_seen || !content_type || length!=9)return -400;
  if(n-body<length)return 0;
  if(!equal(s+body,"enabled=",8) || (s[body+8]!='0' && s[body+8]!='1'))return -400;
  ssid[0]=(uint8_t)(s[body+8]-'0');*sn=1;*pn=0;return route;
 }
 if(route>=12) {
  if(route!=13){if(length)return -400;return route;}
  if(!length_seen || !content_type || !length)return -400;
  if(n-body<length)return 0;
  RuntimeSettings settings;
  uint32_t ir,layout,analysis;
  if(!settings_form(s+body,length,&settings,&ir,&layout,&analysis))return -400;
  const uint8_t *bytes=(const uint8_t *)&settings;
  for(unsigned i=0;i<sizeof(settings);i++)if(i<32)ssid[i]=bytes[i];else password[i-32]=bytes[i];
  *sn=32;*pn=sizeof(settings)-32;
  if(ir || layout)password[(*pn)++]=ir?(uint8_t)(ir-1):UINT8_MAX;
  if(layout){
   password[(*pn)++]=(uint8_t)layout;
   password[(*pn)++]=(uint8_t)(layout>>8);
   password[(*pn)++]=(uint8_t)analysis;
  }
  return route;
 }
 if(route==10 || route==11) {
  if(!length_seen || !content_type || !length)return -400;
  if(n-body<length)return 0;
  const char *a=route==10?"interval_s=":"batch=";
  const char *b=route==10?"flush_samples=":"row=";
  unsigned an=0,bn=0;while(a[an])an++;while(b[bn])bn++;
  if(length<an+bn+3 || !equal(s+body,a,an))return -400;
  unsigned i=an;*sn=*pn=0;
  while(i<length && s[body+i]!='&') {
   if(s[body+i]<'0' || s[body+i]>'9' || *sn>=6)return -400;
   ssid[(*sn)++]=s[body+i++];
  }
  if(!*sn || i>=length || length-(++i)<bn || !equal(s+body+i,b,bn))return -400;
  i+=bn;
  while(i<length) {
   if(s[body+i]<'0' || s[body+i]>'9' || *pn>=6)return -400;
   password[(*pn)++]=s[body+i++];
  }
  return *pn?route:-400;
 }
 if(route!=2) {if(route==4 && length)return -400;return route;}
 if(!length_seen || !content_type)return -400;
 if(n-body<length)return 0;
 unsigned seen=0;*sn=*pn=0;
 for(unsigned i=0;i<length;) {
  unsigned end=i;while(end<length && s[body+end]!='&')end++;
  unsigned eq=i;while(eq<end && s[body+eq]!='=')eq++;
  if(eq==end)return -400;
  int count;
  if(eq-i==4 && equal(s+body+i,"ssid",4)) {
   if(seen&1)return -400;
   count=decode(s+body+eq+1,end-eq-1,ssid,32);if(count<=0)return -400;
   *sn=(unsigned)count;seen|=1;
  } else if(eq-i==8 && equal(s+body+i,"password",8)) {
   if(seen&2)return -400;
   count=decode(s+body+eq+1,end-eq-1,password,63);if(count<0 || (count>0 && count<8))return -400;
   for(int j=0;j<count;j++)if(password[j]<32 || password[j]>126)return -400;
   *pn=(unsigned)count;password[count]=0;seen|=2;
  } else return -400;
  i=end+1;
 }
 return seen==3?2:-400;
}
#include "wifi_portal_assets.h"
