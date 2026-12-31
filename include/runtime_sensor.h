#pragma once
#include <stdint.h>
/* API 1.30: explicit manual spectral exposure. All hardware gains 0..12;
 * atime 0..255, astep 0..65534, not both zero. No AE gain whitelist.
 * Integration us is rounded to nearest us in telemetry; exact time is
 * (atime+1)*(astep+1)*2.78us. Saturation flags/raw data are retained. */
typedef struct { uint32_t gain_code,atime,astep; } RuntimeSpectralExposure;
#define RUNTIME_SENSOR_SPECTRAL 1U
#define RUNTIME_SENSOR_UV 2U
#define RUNTIME_SENSOR_ALS 3U
#define RUNTIME_SENSOR_FLICKER 4U
#define RUNTIME_SENSOR_COLOR 5U
#define RUNTIME_SENSOR_ILLUMINANCE 6U
/* ILLUMINANCE values[0]: millilux, LTR390 WFAC=1.
 * Legacy blocking FLICKER values[0]: FD_STATUS bits 0..5; 100/120 Hz only. */
/* API 1.15 cached FLICKER count=8: [0] reserved (0; not FD_STATUS),
 * [1] dominant frequency mHz (0=unavailable), [2] nominal Fs mHz,
 * [3] sample count, [4] nominal window us, [5] modulation per mille,
 * [6] analysis status, [7] strongest peak-band energy per mille (diagnostic).
 * API 1.19 adds LOW_CONFIDENCE and TRACKED. EDGE has no numeric estimate.
 * 20..900 Hz nominal estimates; >=900 Hz is near-Nyquist/uncertain.
 * Aliasing above Nyquist cannot be excluded. Legacy blocking read remains
 * hardware 100/120 Hz, count=1. ESTIMATED: sensor clock uncalibrated. */
enum { RUNTIME_FLICKER_OK, RUNTIME_FLICKER_LOW, RUNTIME_FLICKER_EDGE,
       RUNTIME_FLICKER_OVERFLOW, RUNTIME_FLICKER_CLIPPED, RUNTIME_FLICKER_LOW_CONFIDENCE };
/* COLOR: x,y in millionths, CCT kelvin (0=inapplicable),
 * white-light tone class, low-confidence source candidate (0 unknown,
 * 1 thermal, 2 daylight, 3 LED/fluorescent, 4 narrow-band).
 * API 1.7 COLOR count=6: values[5] is signed int32 Ra milli-points,
 * encoded in uint32, UINT32_MAX = inapplicable. ESTIMATED is set.
 * API 1.13 COLOR count=11: values[6] selected counts, [7] Planckian
 * distance, [8] reference distance (both uv millionths, UINT32_MAX
 * when unavailable), [9] Ra reference K, [10] Ra diagnostic status.
 * API 1.24 COLOR count=13: [11] experimental TCS3448 millilux
 * (UINT32_MAX=unavailable), [12] board calibration ID (0=unavailable).
 * xy/CCT use calibrated-channel poly2 XYZ; lux is an independent poly2 head.
 * XYZ Y is not forced to equal lux. Calibration ID identifies Lux/XYZ/Duv;
 * COLOR values[5] defaults to SPD-derived Ra; settings can select the direct head,
 * marked by RA_DIRECT. RuntimeLightQuality
 * retains SPD-derived Ri/Ra; physical spectral integrals use the single-CNN SPD.
 * The separate RuntimeSpectrum.model_id identifies that model. EML/PPFD/CS
 * scale its relative shape using the independent same-capture poly2 Lux.
 * RANGE also denotes unsupported or nonphysical regression estimates.
 * Reference spectral numerical entry points can still report REFERENCE_FAR.
 * XYZ_CORRECTED marks an applied experimental correction, not accuracy certification. */
enum {
 RUNTIME_COLOR_OK, RUNTIME_COLOR_LOW, RUNTIME_COLOR_CLIPPED,
 RUNTIME_COLOR_RANGE, RUNTIME_COLOR_REFERENCE_FAR, RUNTIME_COLOR_INVALID
};
#define RUNTIME_SENSOR_SOURCE_UNKNOWN 0U
#define RUNTIME_SENSOR_SOURCE_WARM 1U
#define RUNTIME_SENSOR_SOURCE_NEUTRAL 2U
#define RUNTIME_SENSOR_SOURCE_COOL 3U
#define RUNTIME_SENSOR_SOURCE_COLORED 4U
#define RUNTIME_SENSOR_SATURATED 1U
#define RUNTIME_SENSOR_ESTIMATED 2U
#define RUNTIME_SENSOR_XYZ_CORRECTED 8U
#define RUNTIME_SENSOR_CRI_DIAGNOSTIC 16U
/* API1.34 COLOR Ra is configurable; this bit identifies direct-head readings. */
#define RUNTIME_SENSOR_RA_DIRECT 64U
#define RUNTIME_SENSOR_UV_CORRECTED 128U /* UV values[1] is a valid factory multiplier. */
#define RUNTIME_SENSOR_OK 0
#define RUNTIME_SENSOR_INVALID (-1)
#define RUNTIME_SENSOR_UNAVAILABLE (-2)
#define RUNTIME_SENSOR_IO (-3)
#define RUNTIME_SENSOR_TIMEOUT (-4)
#define RUNTIME_SENSOR_STOPPED (-5)
#define RUNTIME_SENSOR_BUSY (-6)
/* Fixed-width ABI. Only successful calls publish a frame.
 * spectral values: FZ,FY,FXL,NIR,VIS0,UNUSED0,F2,F3,F4,F6,
 * VIS1,UNUSED1,F1,F7,F8,F5,VIS2,UNUSED2 (ADC5 disconnected).
 * Spectral auto-exposure/raw-count saturation uses enabled ADC0..4 slots;
 * UNUSED0/1/2 stay in raw telemetry but never set the peak. Hardware ALS
 * saturation flags remain authoritative, including in fixed-exposure reads.
 * VIS combines VISLT/VISRB. Legacy labels VIS_TL/VIS_BR described the
 * same array positions incorrectly; count/order/normalization are unchanged.
 * UV/ALS: values[0] is the unchanged raw count.
 * API 1.57 UV count=2: values[1] is Q16.16 response multiplier (65536
 * when absent). UV_CORRECTED identifies a valid factory UV record.
 * Apply once to exposure-normalized response before the shared UVI model.
 * ALS retains count=1. Legacy UV count=1 implies unity, uncalibrated.
 * COLOR / FLICKER / ILLUMINANCE: see definitions above. */
typedef struct {
 uint32_t sensor, timestamp_ms, integration_us, gain_milli, flags, count;
 uint32_t values[18];
} RuntimeSensorReading;

#define RUNTIME_FLICKER_WAVEFORM_SAMPLES 512U
#define RUNTIME_FLICKER_TRACKED 4U /* frequency accepted with recent history */
/* API 1.17. The summary and raw detector counts share one capture.
 * count is zero if acquisition did not complete (e.g. FIFO overrun). */
typedef struct {
 RuntimeSensorReading summary;
 uint32_t count;
 uint16_t samples[RUNTIME_FLICKER_WAVEFORM_SAMPLES];
} RuntimeFlickerWaveform;

/* API 1.29: one SPECTRAL capture, shared with COLOR. Independent validity
 * bits: lux-dependent quantities can be unavailable while CRI/Duv are valid.
 * All are engineering estimates, not an Opple sensor polynomial emulation.
 * INT32_MIN / UINT32_MAX are unavailable; valid zero is a measurement. */
#define RUNTIME_QUALITY_CRI 1U
#define RUNTIME_QUALITY_DUV 2U
#define RUNTIME_QUALITY_EML 4U
#define RUNTIME_QUALITY_CS 8U
#define RUNTIME_QUALITY_PPFD 16U
#define RUNTIME_QUALITY_SPD_CLIPPED 65536U /* negative bins clipped for EML/CS/PPFD only */
typedef struct {
 uint32_t timestamp_ms,flags,valid,calibration_id;
 int32_t ri[14],ra,r_mean,duv_micro; /* milli-points; signed CIE 1960 Duv x1e6 */
 uint32_t eml_millilux,cs_million,ppfd_milli; /* lx x1000, CS x1e6, umol/m2/s x1000 */
} RuntimeLightQuality;

/* API1.31: CNN reconstructed (current backend C02 E3 W8A16) relative SPD, 380..780nm inclusive /1nm.
 * Display samples are peak-normalized U16, not absolute W/m2/nm.
 * shape_hash is FNV1a of the401 pre-display UQ24 uint32 bins, little endian.
 * Timing fields are measured microseconds; capture_us is millisecond-resolved.
 * valid=0 denotes an invalid/low/saturated estimate (status gives reason).
 * calibration_id is Lux/XYZ; model_id independently identifies the SPD model. */
#define RUNTIME_SPECTRUM_POINTS 401U
#define RUNTIME_SPECTRUM_MODEL_ID 2026120109U
typedef struct {
 uint32_t timestamp_ms,flags,valid,calibration_id,model_id,integration_us,gain_milli;
 uint32_t status,shape_hash,cnn_us,color_us,quality_us,processing_us,capture_us,latency_us,stack_min_free;
 uint16_t values[RUNTIME_SPECTRUM_POINTS];
 uint16_t reserved;
} RuntimeSpectrum;

/* API1.33: P01 empirical_fixed E3 W8A16, relative energy SPD 380..780.
 * Absolute photon estimates use frozen poly2 lux + reconstructed V(lambda).
 * Photon bands: B400..500, G500..600, R600..700; ePAR400..750,
 * FR700..750 (all trapezoidal, shared boundary endpoints half weighted).
 * DLI12 is a constant-light projection, not an accumulated daily reading. */
#define RUNTIME_PLANT_MODEL_ID 2026113001U
#define RUNTIME_PLANT_SHAPE 1U
#define RUNTIME_PLANT_ABSOLUTE 2U
typedef struct {
 RuntimeSpectrum spectrum;
 uint32_t valid,ppfd_milli,eppfd_milli,fr_milli,blue_permille,green_permille,red_permille,rb_milli,dli12_milli;
} RuntimePlant;
