#include "runtime_api.h"
#include <stddef.h>

int app_main(const RuntimeApi *api)
{
 if(!api || api->version<0x10002 ||
    api->size<offsetof(RuntimeApi,display_draw)+sizeof(api->display_draw))return 1;
 static const char message[]="tinySpec SDK minimal App";
 api->log(message,sizeof(message)-1);
 api->display_fill(0x001f);
 while(!api->should_stop()) {
  if(api->key_pressed())break;
  api->sleep_ms(20);
 }
 return 0;
}
