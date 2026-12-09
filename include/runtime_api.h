#pragma once
#include <stdint.h>
#include "runtime_sensor.h"
#include "runtime_display.h"
#include "runtime_power.h"
#include "runtime_recorder.h"
#include "runtime_flash.h"
#include "runtime_radio.h"
#include "runtime_wireless.h"
#include "runtime_settings.h"
/* No IDF types or private driver headers in this ABI. Legacy drawing and
 * sensor_read are synchronous; sensor_cached only copies Runtime data.
 * Log borrows bytes only for the call; USB delivery is best-effort and
 * a full Runtime queue drops logs without blocking the App. Apps must release all resources before return. */
#define RUNTIME_API_VERSION 0x00010023U
#define RUNTIME_CAP_DISPLAY 1U
#define RUNTIME_CAP_BOARD 2U
#define RUNTIME_CAP_SPECTRAL 4U
/* LTR390 UV and ambient light passed chip ID and initialization at boot. */
#define RUNTIME_CAP_UV_ALS 8U
#define RUNTIME_CAP_WIFI 16U
#define RUNTIME_CAP_BLE 32U
typedef struct {
 uint32_t version, size, capabilities;
 uint32_t (*millis)(void);
 void (*sleep_ms)(uint32_t);
 int32_t (*should_stop)(void);
 void (*log)(const char *, uint32_t);
 int32_t (*display_fill)(uint16_t rgb565);
 int32_t (*key_pressed)(void);
 /* API 1.1: synchronous fresh measurement, bounded wait and cooperative stop. */
 int32_t (*sensor_read)(uint32_t kind, RuntimeSensorReading *, uint32_t size);
 /* API 1.2: query geometry and synchronously draw; see runtime_display.h. */
 int32_t (*display_get_info)(RuntimeDisplayInfo *, uint32_t size);
 int32_t (*display_draw)(const RuntimeDisplayDraw *, uint32_t size);
 /* API 1.6: fade screen out over 500ms and wait for stable key release.
  * While VBUS is present, keep peripherals powered and return 0 after a
  * fresh key press/release restores the backlight. Unplugging allows sleep.
  * Deep sleep never returns: key/VBUS wake boots IAP, Runtime and peripherals
  * from scratch; App restarts only according to its saved autostart policy.
  * Returns 1 for STOP before shutdown commits, -1 for wake setup failure.
  * After commit USB/STOP are unavailable until the next boot.
  * App RAM, display contents and sensor caches do not survive. */
 int32_t (*standby)(void);
 /* API 1.5: read-only Runtime cache. This call never starts a conversion,
  * accesses I2C or waits for integration. Repeated reads may return the same
  * timestamp; callers deduplicate it. BUSY means no first sample yet or a
  * transient cache lock. Other errors invalidate that kind's cached sample.
  * COLOR/ILLUMINANCE share the source SPECTRAL/ALS frame's timestamp.
  * Nonzero return leaves output unchanged. Runtime owns all sampling cadence. */
 int32_t (*sensor_cached)(uint32_t kind,RuntimeSensorReading *,uint32_t size);
 /* API 1.7: read-only Runtime power cache, refreshed at 1Hz independently
  * of App reads. No ADC, GPIO, delay, heap or I2C in this call. Repeated
  * reads may return the same timestamp. Output unchanged on failure.
  * BUSY means no first sample yet or a transient cache lock.
  * percentage is explicitly an estimate; see runtime_power.h. */
 int32_t (*power_read)(RuntimePowerReading *,uint32_t size);
 /* API 1.8: bounded passive scan (Wi-Fi <=6s, BLE <=13s plus driver
  * init/cleanup). Cooperatively stops; output unchanged on failure.
  * Runtime owns callbacks and releases radio resources before returning. */
 int32_t (*radio_scan)(uint32_t kind,RuntimeRadioScan *,uint32_t size);
 /* API 1.9 (1.10 adds mode and saved-network commands): persistent Wi-Fi/BLE sessions and nonblocking IPv4 sockets.
  * Poll status/events for asynchronous completion. See runtime_wireless.h.
  * Requests and responses may not overlap. Both sizes must match exactly.
  * Responses are copied even on error (native status/errno may be present).
  * App return and standby automatically close all sessions. */
 int32_t (*wifi_control)(const RuntimeWifiRequest *,uint32_t,RuntimeWifiResponse *,uint32_t);
 int32_t (*ble_control)(const RuntimeBleRequest *,uint32_t,RuntimeBleResponse *,uint32_t);
 int32_t (*net_control)(const RuntimeNetRequest *,uint32_t,RuntimeNetResponse *,uint32_t);
 /* API 1.11: Runtime-owned double-buffered DMA; see runtime_display.h. */
 int32_t (*display_stream_begin)(const RuntimeDisplayRegion *,uint32_t);
 int32_t (*display_stream_acquire)(RuntimeDisplayBuffer *,uint32_t);
 int32_t (*display_stream_submit)(uint32_t token,uint32_t rows);
 int32_t (*display_stream_end)(void);
 /* API 1.12: linear PWM brightness, 0..1000 permille (0=off).
  * Bounded, no fade/wait. DISPLAY_* result; cancelled standby restores it. */
 int32_t (*display_set_backlight)(uint32_t permille);
 /* API 1.16: one byte of App state across deep sleep. Read once on
  * startup (zero if unavailable), then save whenever the state changes. */
 uint8_t (*take_sleep_state)(void);
 void (*save_sleep_state)(uint8_t state);
 /* API 1.17: copy the latest complete flicker window without I2C. */
 int32_t (*flicker_cached)(RuntimeFlickerWaveform *,uint32_t size);
 /* API 1.18: prioritize consecutive flicker windows while the App displays them. */
 void (*flicker_focus)(uint32_t enabled);
 /* API 1.23: App-tail compact-channel low-power autonomous recording and persisted configuration. */
 int32_t (*recorder_control)(const RuntimeRecorderRequest *,uint32_t,RuntimeRecorderResponse *,uint32_t);
 /* API 1.22: nonblocking live App slot capacity; see runtime_flash.h. */
 int32_t (*app_flash_info)(RuntimeAppFlashInfo *,uint32_t size);
 /* API 1.26: fresh spectral measurement, 50.04ms. API 1.30 permits gain codes 0..12.
  * Blocking, cooperative stop; restores automatic exposure settings on return.
  * Saturated frames retain their raw counts and flags for diagnostics. */
 int32_t (*sensor_fixed_gain)(uint32_t gain_code,RuntimeSensorReading *,uint32_t size);
 /* API 1.27: temporary diagnostic backlight ownership (120s lease).
  * 0..1000=set, 65534=query, 65535=release. Returns current permille or DISPLAY_* error. */
 int32_t (*display_calibration_backlight)(uint32_t value);
 /* API 1.28: fixed spectral exposure, restores normal AE on return.
  * API 1.30 allows all hardware gain codes 0..12, timing level 0..10:
  * 50040,25020,10008,5004,2502,100080,200160,500400,799806,2001600,5004000 us.
  * The two diagnostic long presets are not used by daily automatic exposure. */
 int32_t (*sensor_fixed_exposure)(uint32_t gain_code,uint32_t timing_level,RuntimeSensorReading *,uint32_t size);
 /* API 1.29: read-only cached light quality, no acquisition or I2C.
  * Same error/unchanged-output and nonblocking lock rules as sensor_cached.
  * EML: equal-energy normalization; CS: CLA 2.0, 1h / factor 1;
  * PAR: 400..700nm photon flux density. See Docs/SDK_API.md. */
 int32_t (*light_quality_cached)(RuntimeLightQuality *,uint32_t size);
 /* API 1.30: policy-free manual gain/ATIME/ASTEP, blocking and stoppable.
  * Fresh raw frame, unchanged output on error; restore normal AE on return.
  * See RuntimeSpectralExposure for hardware validation and exact timing. */
 int32_t (*sensor_manual_exposure)(const RuntimeSpectralExposure *,uint32_t request_size,RuntimeSensorReading *,uint32_t size);
 /* API1.31: read-only, Runtime-owned single-CNN spectrum cache. No I2C. */
 int32_t (*spectrum_cached)(RuntimeSpectrum *,uint32_t size);
 /* API 1.32: persisted device preferences. READ/RESET write output on success;
  * WRITE validates the whole record, commits NVS before applying. App task only. */
 int32_t (*settings_control)(uint32_t op,RuntimeSettings *,uint32_t size);
 /* API1.33: cached independent plant model; focus enables background inference. */
 int32_t (*plant_cached)(RuntimePlant *,uint32_t size);
 void (*plant_focus)(uint32_t enabled);
} RuntimeApi;

/* Boot capability only. No I2C, and independent of transient sample errors. */
static inline int runtime_has_uv(const RuntimeApi *api)
{
 return (api->capabilities&RUNTIME_CAP_UV_ALS)!=0;
}
