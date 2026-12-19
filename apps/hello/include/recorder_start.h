#pragma once
#include <stddef.h>
#include "runtime_api.h"

/* Shared by hotspot and BLE. RUN still validates power in Runtime. */
static inline int recorder_start_check(const RuntimeApi *api)
{
 if(api->version<0x10017 ||
    api->size<offsetof(RuntimeApi,recorder_control)+sizeof(api->recorder_control) ||
    !api->recorder_control)return 2;
 RuntimePowerReading power={0};
 if(!api->power_read || api->power_read(&power,sizeof(power)) ||
    (power.flags&RUNTIME_POWER_USB))return 4;
 RuntimeRecorderRequest request={.op=RECORDER_STATUS};
 RuntimeRecorderResponse response={0};
 return api->recorder_control(&request,sizeof(request),&response,sizeof(response)) ||
        !response.capacity ? 5 : 0;
}
