#pragma once
#include "runtime_sensor.h"
#include "color_plot.h"
/* Matrix preview using bounded signed fixed-point products. Display alone clips
 * negative bins; production metrics use independent channel matrices. */
static inline int calibrated_spectrum(const RuntimeSensorReading *frame,uint32_t values[12])
{
 if(!frame || frame->sensor!=RUNTIME_SENSOR_SPECTRAL || frame->count!=18 ||
    !frame->integration_us || (frame->flags&RUNTIME_SENSOR_SATURATED))return 0;
 unsigned gain=0;
 while(gain<sizeof(color_plot_gains)/sizeof(color_plot_gains[0]) && color_plot_gains[gain]!=frame->gain_milli)gain++;
 if(gain==sizeof(color_plot_gains)/sizeof(color_plot_gains[0]))return 0;
 unsigned dark=0;
 while(dark<sizeof(color_plot_dark_gain)/sizeof(color_plot_dark_gain[0]) &&
       (color_plot_dark_gain[dark]!=frame->gain_milli || color_plot_dark_time[dark]!=frame->integration_us))dark++;
 if(dark==sizeof(color_plot_dark_gain)/sizeof(color_plot_dark_gain[0]))return 0;
 /* us * 50/139 equals us * 18000/50040; cap before multiplying.
  * Avoid 64-bit division helpers in the freestanding RV32 App. */
 uint32_t full=frame->integration_us>=182188?65535:frame->integration_us*50U/139U;
 if(!full)return 0;
 uint32_t total=0,peak=0,bands[12];int32_t samples[13];
 for(unsigned j=0;j<13;j++) {
  unsigned raw=frame->values[color_plot_slots[j]];
  if(raw>=full)return 0;
  if(j!=5 && j!=11 && j!=12)total+=raw;
  samples[j]=(int32_t)raw-(int32_t)color_plot_dark_raw[dark][j];
 }
 if(total<=30)return 0;
 for(unsigned i=0;i<12;i++) {
  int32_t v=0;for(unsigned j=0;j<13;j++)v+=samples[j]*color_plot_matrices[gain][i][j];
  bands[i]=v>0?(uint32_t)v:0;if(bands[i]>peak)peak=bands[i];
 }
 if(!peak)return 0;
 unsigned shift=0;while((peak>>shift)>65535)shift++;peak>>=shift;
 for(unsigned i=0;i<12;i++)values[i]=((bands[i]>>shift)*65535U)/peak;
 return 1;
}
