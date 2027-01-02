#include "runtime_flash_measure.h"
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
#include "runtime_ir.h"
#include "runtime_key.h"
#define RUNTIME_API_VERSION 0x0001003aU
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
  * percentage is explicitly an estimate; API 1.36 appends battery_temp_mc. */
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
 /* API 1.16: one byte of App state across deep sleep (or timed light sleep
  * in API 1.56). Read once after wake (zero if unavailable), then save
  * whenever the state changes. */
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
  * WRITE validates the whole record, commits NVS before applying. App task only.
  * API 1.39 uses settings v6 with a complete page order. */
 int32_t (*settings_control)(uint32_t op,RuntimeSettings *,uint32_t size);
 /* API1.33: cached independent plant model; focus enables background inference. */
 int32_t (*plant_cached)(RuntimePlant *,uint32_t size);
 void (*plant_focus)(uint32_t enabled);
 /* API 1.41: device spectrum peak preference, -1 reads and 0/1 persists.
  * Returns the preference or a negative error. App task only. */
 int32_t (*spectrum_peak_preference)(int32_t value);
 /* API 1.42: shared USB, Wi-Fi and BLE queries. App callers supply
  * an aligned RUNTIME_QUERY_MAX-byte reply buffer. Status uses USB codes. */
 uint32_t (*query_read)(uint32_t op,const uint8_t *request,uint32_t length,
                       void *reply,uint32_t capacity,uint32_t *written);
 /* API 1.43: serialized flash session; CONFIGURE resets and starts.
  * READ is cached; config may be NULL except for CONFIGURE. */
 int32_t (*flash_control)(uint32_t op,const RuntimeFlashConfig *,uint32_t config_size,RuntimeFlashReading *,uint32_t size);
 /* 1.44: replace this App's continuous demand, or queue one frame per
  * requested source when once=1. Cache reads never start hardware. */
 void (*sensor_demand)(uint32_t mask,uint32_t once);
 /* 1.45: App task advertises readiness and takes any queued gesture. */
 uint32_t (*take_remote_key)(uint32_t ready);
 /* API 1.47: cached IR waveform and independent page preference. */
 int32_t (*ir_cached)(RuntimeIrReading *,uint32_t size);
 int32_t (*ir_preference)(int32_t value);
 /* API 1.51: publish page status for host inspection. Page selection uses take_remote_key. */
 void (*publish_app_page)(uint32_t page,uint32_t available);
 /* API 1.55 (updated in 1.56): timed sleep (delay_ms >= 1000) with key/VBUS/timer wakeups.
  * flags bit 0 (RUNTIME_STANDBY_SKIP_IAP_SPLASH) asks IAP to skip its boot
  * screen and recovery window on a pure timer wake; 0 shows the IAP boot screen.
  * Bit 1 (RUNTIME_STANDBY_NO_FADE) turns backlight off immediately.
  * While VBUS is present, waits until key press, delay_ms elapsed, or unplug.
  * IAP without a silent-timer capability uses light sleep and resumes this App
  * task, regardless of splash flags. Redraw the display on successful return.
  * App task only. Returns 0 on light sleep or USB wake, 1 for STOP, -1 on error, -2 on invalid args. */
 int32_t (*standby_timer)(uint32_t delay_ms,uint32_t flags);
 /* API 1.55 (updated in 1.56): RUNTIME_WAKE_* bitmask for the deep-sleep boot
  * or most recent successful light-sleep/USB wait wake, or
  * RUNTIME_WAKE_NORMAL (0) if unknown. */
 uint32_t (*wake_source)(void);
 /* API 1.58: nonblocking physical gestures, App task only. RESET discards
  * previous gestures; READ returns a recognized event or latest sampled state. No I2C,
  * display lock, delay, or App callback. Negative error leaves output intact. */
 int32_t (*read_key)(uint32_t op,RuntimeKeyEvent *,uint32_t size);
} RuntimeApi;

#define RUNTIME_STANDBY_SHOW_IAP_SPLASH 0U
#define RUNTIME_STANDBY_SKIP_IAP_SPLASH 1U
#define RUNTIME_STANDBY_NO_FADE 2U
#define RUNTIME_WAKE_NORMAL 0U
#define RUNTIME_WAKE_TIMER 1U
#define RUNTIME_WAKE_KEY 2U
#define RUNTIME_WAKE_VBUS 4U

#define RUNTIME_QUERY_FIXED_GAIN 0x52U
#define RUNTIME_QUERY_FIXED_EXPOSURE 0x54U
#define RUNTIME_QUERY_POWER 0x65U
#define RUNTIME_QUERY_CAPABILITIES 0x66U
#define RUNTIME_QUERY_SETTINGS 0x67U
#define RUNTIME_QUERY_IR 0x69U
#define RUNTIME_QUERY_ENVIRONMENT 0x6bU
/* Empty request, fixed 20-byte <iiIII> response: sensor status, mC,
 * milli-%RH, timestamp, thermal flags. Sensor status 0 retains raw values
 * even when heated; App owns display policy. Clear thermal flag means below
 * an empirical threshold, not verified accuracy. Unknown history is heated. */
#define RUNTIME_ENVIRONMENT_THERMAL_HEATED 1U
#define RUNTIME_QUERY_I2C_PROBE 0x6cU
#define RUNTIME_QUERY_OPCODE_BITMAP_SIZE 32U
#define RUNTIME_REMOTE_KEY_COMMAND 0x64U
#define RUNTIME_REMOTE_KEY_CLICK 1U
#define RUNTIME_REMOTE_KEY_DOUBLE_CLICK 2U
#define RUNTIME_REMOTE_KEY_LONG_PRESS 3U
#define RUNTIME_REMOTE_KEY_GESTURES 7U
/* take_remote_key: bit 0 is readiness, bits 1..13 are available page IDs. */
#define RUNTIME_REMOTE_PAGE_COMMAND 0x68U
#define RUNTIME_REMOTE_PAGE_BASE 0x100U
#define RUNTIME_REMOTE_PAGE_COUNT 13U
#define RUNTIME_REMOTE_PAGE_RELEASE 0xfdU
#define RUNTIME_REMOTE_PAGE_STANDBY 0xfeU
#define RUNTIME_REMOTE_REVOKE_BIT (1U<<15)
#define SENSOR_NEED_SPECTRUM 1U
#define SENSOR_NEED_UV 2U
#define SENSOR_NEED_ALS 4U
#define SENSOR_NEED_FLICKER 8U
#define SENSOR_NEED_PLANT 16U
#define SENSOR_NEED_ALL 31U
#define SENSOR_NEED_IR 32U
static inline uint32_t sensor_need_kind(uint32_t kind)
{
 switch(kind) {
 case RUNTIME_SENSOR_SPECTRAL:case RUNTIME_SENSOR_COLOR:return SENSOR_NEED_SPECTRUM;
 case RUNTIME_SENSOR_UV:return SENSOR_NEED_UV;
 case RUNTIME_SENSOR_ALS:case RUNTIME_SENSOR_ILLUMINANCE:return SENSOR_NEED_ALS;
 case RUNTIME_SENSOR_FLICKER:return SENSOR_NEED_FLICKER;
 default:return 0;
 }
}

#define RUNTIME_QUERY_MAX 964U
#define RUNTIME_COMMAND_MAX 100U
#define RUNTIME_COMMAND_NETWORK_CREDENTIALS 0x80U
#define RUNTIME_COMMAND_SETTINGS_WRITE 0x81U
#define RUNTIME_COMMAND_RECORDER 0x82U
#define RUNTIME_COMMAND_FLASH 0x83U
#define RUNTIME_COMMAND_WAVEFORM 0x84U
#define RUNTIME_COMMAND_NETWORK_STATION 0x85U
#define RUNTIME_COMMAND_NETWORK_SCAN 0x86U
#define RUNTIME_COMMAND_APP_LIFECYCLE 0x87U
#define RUNTIME_COMMAND_DISPLAY_PREFERENCE 0x88U
#define RUNTIME_COMMAND_APP_UPDATE_USB 0x89U
#define RUNTIME_COMMAND_LIVE 0x8aU
#define RUNTIME_COMMAND_FACTORY_CALIBRATION 0x8bU
#define RUNTIME_COMMAND_RTC 0x8cU
#define RUNTIME_COMMAND_PAGE_ORDER 0x8dU
#define RUNTIME_COMMAND_HA_MONITOR 0x8eU
#define RUNTIME_COMMAND_HA_LIVE 0x8fU
#define RUNTIME_COMMAND_HA_MQTT 0x90U
#define RUNTIME_COMMAND_CONNECTION_STATUS 0x91U
#define RUNTIME_COMMAND_RECORDER_DIAGNOSTICS 0x92U
#define RUNTIME_COMMAND_RECORDER_SLEEP_FAULT 0x93U
#define RUNTIME_REMOTE_RECORDER_START 4U
#define RUNTIME_REMOTE_STA_CONNECT 5U
#define RUNTIME_REMOTE_PLANT_RECORDER_START 6U
#define RUNTIME_REMOTE_STANDBY 7U
#define RUNTIME_REMOTE_RELEASE 8U

/* Boot capability only. No I2C, and independent of transient sample errors. */
static inline int runtime_has_uv(const RuntimeApi *api)
{
 return (api->capabilities&RUNTIME_CAP_UV_ALS)!=0;
}
