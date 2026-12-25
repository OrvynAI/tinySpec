#pragma once
#include "connection_ui.h"
#include <string.h>

typedef struct {uint8_t ready,paused,mqtt,connected,bthome,sleep,error;} HaConsoleState;
typedef struct {HaConsoleState value;uint32_t at;int selected;} HaConsole;

static inline HaConsoleState ha_console_read(const RuntimeApi *a)
{
 HaConsoleState s={0};
 uint32_t reply[(RUNTIME_QUERY_MAX+3)/4],written=0;
 uint8_t *p=(uint8_t *)reply,request=12;
 if(!a->query_read || a->query_read(RUNTIME_COMMAND_HA_MQTT,&request,1,reply,sizeof(reply),&written) ||
    written!=4 || p[0]!=2 || p[1]>1)return s;
 s.ready=1;s.paused=p[1];
 if(!a->query_read(RUNTIME_COMMAND_HA_MQTT,NULL,0,reply,sizeof(reply),&written) && written==72) {
  s.mqtt=p[1]!=0;s.connected=p[2]!=0;
 }
 if(!a->query_read(RUNTIME_COMMAND_HA_LIVE,NULL,0,reply,sizeof(reply),&written) && written==1)s.bthome=p[0]!=0;
 request=11;
 if(!a->query_read(RUNTIME_COMMAND_HA_MQTT,&request,1,reply,sizeof(reply),&written) && written==4 && p[0]==1)s.sleep=p[1]!=0;
 return s;
}
static inline void ha_console_draw(const RuntimeApi *a,const HaConsoleState *s)
{
 if(!a->display_fill || !a->display_draw || a->should_stop())return;
 (void)a->display_fill(0);connection_tabs(a,2);
 uint16_t color=s->paused?0xfd20:s->ready?STATUS_LINKED:STATUS_READY;
 connection_rect(a,12,51,296,92,0x0841);
 connection_rect(a,12,51,3,92,color);
 connection_text(a,26,59,"Home Assistant",2,0xffff);
 (void)status_icon_on(a,262,57,status_house_32,32,color,0x0841);
 connection_text(a,27,87,s->error?"CHANGE FAILED - TRY AGAIN":!s->ready?"HA CONTROL UNAVAILABLE":s->paused?"REPORTING OFF (SAVED)":"REPORTING ALLOWED (SAVED)",1,color);
 connection_text(a,27,104,!s->ready?"Status unavailable":s->mqtt?(s->paused?"MQTT blocked":"MQTT enabled"):"MQTT off",1,(s->connected && !s->paused)?STATUS_LINKED:STATUS_READY);
 connection_text(a,177,104,!s->ready?"":s->paused?"BTHome blocked":s->bthome?"BTHome on":"BTHome off",1,STATUS_READY);
 connection_text(a,27,118,!s->ready?"Update Runtime or try again":s->paused?"Stays off after restart":s->sleep?"Sleep MQTT enabled":"Sleep MQTT off",1,0x9cf3);
 connection_text(a,27,130,!s->ready?"Click to switch tabs":s->paused?"Double click: enable reports":"Double click: disable reports",1,0xffff);
 connection_battery(a);
}
static inline void ha_console_enter(const RuntimeApi *a,HaConsole *c)
{
 c->value=ha_console_read(a);c->at=a->millis();ha_console_draw(a,&c->value);
}
static inline void ha_console_poll(const RuntimeApi *a,HaConsole *c)
{
 uint32_t now=a->millis();if((uint32_t)(now-c->at)<1000U)return;
 c->at=now;
 HaConsoleState next=ha_console_read(a);
 if(memcmp(&next,&c->value,sizeof(next))) {c->value=next;ha_console_draw(a,&c->value);}
 else connection_battery(a);
}
static inline void ha_console_toggle(const RuntimeApi *a,HaConsole *c)
{
 c->value=ha_console_read(a);
 if(c->value.ready) {
  uint32_t reply[(RUNTIME_QUERY_MAX+3)/4],written=0;
  uint8_t request[]={12,(uint8_t)!c->value.paused},*p=(uint8_t *)reply;
  int failed=a->query_read(RUNTIME_COMMAND_HA_MQTT,request,2,reply,sizeof(reply),&written) ||
   written!=4 || p[0]!=2 || p[1]!=request[1];
  c->value=ha_console_read(a);c->value.error=failed;
 }
 c->at=a->millis();ha_console_draw(a,&c->value);
}
