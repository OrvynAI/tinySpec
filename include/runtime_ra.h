#pragma once
#include "runtime_sensor.h"
static inline void runtime_ra_select(RuntimeSensorReading *color,const RuntimeLightQuality *q,
                                    int32_t direct,uint32_t source)
{
 if(!color || color->sensor!=RUNTIME_SENSOR_COLOR || color->count<6)return;
 color->flags&=~RUNTIME_SENSOR_RA_DIRECT;
 color->values[5]=UINT32_MAX;
 if(source==1) {
  color->flags|=RUNTIME_SENSOR_RA_DIRECT;
  if(direct!=INT32_MIN)color->values[5]=(uint32_t)direct;
 } else if(q && q->timestamp_ms==color->timestamp_ms && (q->valid&RUNTIME_QUALITY_CRI)) {
  color->values[5]=(uint32_t)q->ra;
 }
}
