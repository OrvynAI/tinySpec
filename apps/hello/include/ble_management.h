#pragma once
#include "recorder_start.h"
#ifndef SETTINGS_VERSION
#define SETTINGS_VERSION 3U
#define SETTINGS_PAGE_COUNT 8U
#endif

/* Management v2 shares the existing acquisition characteristic. Requests
 * start with 2 instead of 1; older Apps ignore them. Max request: 13 bytes.
 * Response: five-byte request header, status, reserved zero, LE words. */
static uint32_t management_word(const uint8_t *p)
{return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}

static void management_put(RuntimeBleRequest *reply,uint32_t word)
{
 if(reply->length+4>sizeof(reply->data))return;
 for(unsigned i=0;i<4;i++)reply->data[reply->length++]=(uint8_t)(word>>(8*i));
}

static void management_settings(RuntimeBleRequest *reply,const RuntimeSettings *s)
{
 const uint32_t values[]={s->version,s->battery_percent,s->blue_percent,s->backlight_auto,
  s->manual_permille,s->idle_timeout_s,s->start_page,s->double_click_record,s->hold_window_ms,
  s->ra_source,s->language,
#if SETTINGS_VERSION >= 7
  s->show_chromaticity,s->show_debug,s->hidden_pages,s->boot_confirm
#else
  UINT32_MAX,UINT32_MAX,UINT32_MAX,UINT32_MAX
#endif
 };
 for(unsigned i=0;i<sizeof(values)/sizeof(*values);i++)management_put(reply,values[i]);
 for(unsigned i=0;i<10;i++)management_put(reply,i<SETTINGS_PAGE_COUNT?s->page_order[i]:UINT32_MAX);
}

static void management_recorder(RuntimeBleRequest *reply,const RuntimeRecorderResponse *s)
{
 const uint32_t values[]={s->interval_s,s->flush_samples,s->batches,s->records,s->pending,s->capacity,
  s->flash_bytes,s->retention_seconds,(uint32_t)s->last_error,s->next_batch,s->next_row,s->done,s->read_count};
 for(unsigned i=0;i<sizeof(values)/sizeof(*values);i++)management_put(reply,values[i]);
}

static unsigned management_run(const RuntimeApi *a,const RuntimeBleResponse *event,RuntimeBleRequest *reply,unsigned visible)
{
 const unsigned op=event->data[2], n=event->length;
 const unsigned skip=event->data[3];
 if(event->data[4] || (skip && (op!=6 || skip!=4)))return 1;
 const unsigned settings=a->version>=0x10020 &&
   a->size>=offsetof(RuntimeApi,settings_control)+sizeof(a->settings_control) && a->settings_control;
 const unsigned recorder=a->version>=0x10017 &&
   a->size>=offsetof(RuntimeApi,recorder_control)+sizeof(a->recorder_control) && a->recorder_control;
 if(op==0 && n==5) {
  management_put(reply,(settings?1U:0U)|(recorder?2U:0U)|(a->power_read?4U:0U));
  management_put(reply,settings?SETTINGS_VERSION:0);
  management_put(reply,recorder?1:0);
  return 0;
 }
 if(op==10) {
  if(n!=5)return 1;
  if(!a->power_read)return 2;
  RuntimePowerReading power={0};
  if(a->power_read(&power,sizeof(power)))return 3;
  management_put(reply,power.timestamp_ms);
  management_put(reply,power.battery_mv);
  management_put(reply,power.percentage);
  management_put(reply,power.flags);
  return 0;
 }
 if((op>=1 && op<=3) || op==9) {
  if(!settings)return 2;
  if(op!=1 && !visible)return 6;
  RuntimeSettings settings_value;
  if(op==2 || op==9) {
   if(n!=(op==2?13:5+SETTINGS_PAGE_COUNT))return 1;
   if(a->settings_control(SETTINGS_READ,&settings_value,sizeof(settings_value)))return 3;
   uint32_t *fields[]={&settings_value.battery_percent,&settings_value.blue_percent,&settings_value.backlight_auto,
    &settings_value.manual_permille,&settings_value.idle_timeout_s,&settings_value.start_page,
    &settings_value.double_click_record,&settings_value.hold_window_ms,&settings_value.ra_source,
    &settings_value.language,
#if SETTINGS_VERSION >= 7
    &settings_value.show_chromaticity,&settings_value.show_debug,&settings_value.hidden_pages,&settings_value.boot_confirm
#endif
   };
   uint32_t field=management_word(event->data+5),value=management_word(event->data+9);
   if(op==9) {
    for(unsigned i=0;i<SETTINGS_PAGE_COUNT;i++)settings_value.page_order[i]=event->data[5+i];
   } else {
    if(field>=sizeof(fields)/sizeof(*fields))return 1;
    *fields[field]=value;
   }
   if(!runtime_settings_valid(&settings_value))return 1;
   if(a->settings_control(SETTINGS_WRITE,&settings_value,sizeof(settings_value)))return 3;
  } else if(n!=5)return 1;
  if(a->settings_control(op==3?SETTINGS_RESET:SETTINGS_READ,&settings_value,sizeof(settings_value)))return 3;
  management_settings(reply,&settings_value);
  return 0;
 }
 if(op<4 || op>8)return 2;
 if(!recorder)return 2;
 if((op==5 || op==7 || op==8) && !visible)return 6;
 if(op>=7)return n==5?recorder_start_check(a):1;
 if(n!=(op==4?5:13))return 1;
 RuntimeRecorderRequest request={.op=op==4?RECORDER_STATUS:op==5?RECORDER_CONFIGURE:RECORDER_READ};
 if(op==5){request.interval_s=management_word(event->data+5);request.flush_samples=management_word(event->data+9);}
 if(op==6){request.batch=management_word(event->data+5);request.row=management_word(event->data+9);}
 RuntimeRecorderResponse response={0};
 if(a->recorder_control(&request,sizeof(request),&response,sizeof(response)))return 5;
 unsigned end=response.read_count;
 if(op==6) {
  if(skip && skip>=end)return 1;
  if(end>skip+4){
   end=skip+4;
   response.next_batch=request.batch;response.next_row=request.row;response.done=0;
  }
  response.read_count=end-skip;
 }
 management_recorder(reply,&response);
 if(op==6) {
  const RuntimeRecorderBatchInfo *b=&response.batch_info;
  management_put(reply,b->boot_id);management_put(reply,b->first_slot_ms);
  management_put(reply,b->interval_s);management_put(reply,b->gain_milli);
  management_put(reply,b->integration_us);
  for(unsigned row=skip;row<end;row++)for(unsigned ch=0;ch<18;ch++){
   uint16_t value=response.read_records[row].channels[ch];
   reply->data[reply->length++]=(uint8_t)value;
   reply->data[reply->length++]=(uint8_t)(value>>8);
  }
 }
 return 0;
}
