#pragma once
#include "runtime_api.h"
void spectrum_display_init(const RuntimeApi *api,unsigned page);
void spectrum_display_update(const RuntimeApi *api, const RuntimeSensorReading *frame, int32_t error);
void spectrum_display_metric(const RuntimeApi *api, uint32_t kind, const RuntimeSensorReading *frame, int32_t error);
void spectrum_display_power(const RuntimeApi *api, const RuntimePowerReading *reading);
void spectrum_display_animate(const RuntimeApi *api);
void spectrum_display_show(const RuntimeApi *api,unsigned page);
void spectrum_display_toggle_f5(const RuntimeApi *api);
void spectrum_display_glass_reference(const RuntimeApi *api);
void spectrum_display_toggle_hold(const RuntimeApi *api);
void spectrum_hold_begin(uint32_t now);
void spectrum_hold_cancel(void);
void spectrum_hold_poll(const RuntimeApi *api,uint32_t now);
int spectrum_hold_cycle(const RuntimeApi *api);
void spectrum_hold_abort_pending(void);

int spectrum_display_is_held(void);
int spectrum_display_plant_recording(void);
void spectrum_display_plant_record_toggle(const RuntimeApi *api);

void spectrum_display_charging(const RuntimeApi *,const RuntimePowerReading *,int known,uint32_t now,int force);
void spectrum_display_boot_clock(const RuntimeApi *,int64_t utc_ms,int32_t tz_min,
                                 int rtc_valid,uint32_t elapsed_ms,uint32_t duration_ms,
                                 int armed,const RuntimePowerReading *,int power_known,int force);
