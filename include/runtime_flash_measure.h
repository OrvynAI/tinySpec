#pragma once
#include <stdint.h>
/* Flash API 1.43. Energy is exposure (lux seconds), never instantaneous lux.
 * Fixed physical order: FZ, FY, FXL, NIR, CLEAR. */
#define FLASH_CHANNELS 5U
#define FLASH_SAMPLES 16U
#define FLASH_READ 0U
#define FLASH_START 1U
#define FLASH_STOP 2U
#define FLASH_RESET 3U
#define FLASH_CONFIGURE 4U
#define FLASH_COMPARE_NEXT 5U
#define FLASH_RUNNING 1U
#define FLASH_BASELINE_READY 2U
#define FLASH_CONVERGED 4U
#define FLASH_RESULT_VALID 8U
#define FLASH_ESTIMATED 16U
#define FLASH_FAULT 32U
/* Latest completed detection, independent of the rolling aggregate. */
#define FLASH_OUTCOME_MASK (15U << 6)
#define FLASH_OUTCOME_ACCEPTED (1U << 6)
#define FLASH_OUTCOME_SATURATED (2U << 6)
#define FLASH_OUTCOME_WEAK (3U << 6)
#define FLASH_OUTCOME_LONG (4U << 6)
#define FLASH_OUTCOME_GAP (5U << 6)
#define FLASH_OUTCOME_ENERGY (6U << 6)
#define FLASH_OUTCOME_COLOR (7U << 6)
#define FLASH_OUTCOME_STOPPED (8U << 6)
/* Independent saturation evidence for the latest completed detection. */
#define FLASH_SAT_CHIP (1U << 10)
#define FLASH_SAT_THRESHOLD (1U << 11)
#define FLASH_SAT_ANALOG (1U << 12)
#define FLASH_SAT_DIGITAL (1U << 13)
#define FLASH_SHORT_STEP (1U << 14)
#define FLASH_RECOVERING (1U << 15)
#define FLASH_FIXED_TEST (1U << 16)
#define FLASH_VISLT_OFF (1U << 17)
#define FLASH_VISRB_OFF (1U << 18)
#define FLASH_VIS_MASK (FLASH_VISLT_OFF | FLASH_VISRB_OFF)
#define FLASH_SAT_MASK (FLASH_SAT_CHIP | FLASH_SAT_THRESHOLD | FLASH_SAT_ANALOG | FLASH_SAT_DIGITAL)
/* Ratios in parts per million; ADC thresholds in raw counts at current gain. */
typedef struct {
 uint32_t baseline_frames,settle_frames,baseline_alpha_ppm;
 uint32_t trigger_counts,trigger_relative_ppm,noise_multiplier;
 uint32_t release_ratio_ppm,quiet_frames,max_event_frames;
 uint32_t min_energy_counts,cluster_ppm,convergence_ppm,min_samples;
 uint32_t saturation_counts,gain_low_counts,gain_high_counts;
 uint32_t initial_gain,min_gain,max_gain,max_gap_ms;
 uint32_t shape_tolerance_ppm,cluster_support,window_samples;
} RuntimeFlashConfig;
static inline RuntimeFlashConfig runtime_flash_default(void)
{
 return (RuntimeFlashConfig){16,3,31250,24,150000,6,200000,2,32,
  40,80000,20000,3,3500,300,2800,1,0,12,40,100000,2,16};
}
typedef struct {
 uint32_t flags,detected,valid,invalid,selected,gain_milli,deviation_ppm;
 uint32_t timestamp_ms,cct,x_micro,y_micro;
 int32_t duv_micro,error;
 uint32_t millilux_seconds,revision;
} RuntimeFlashReading;
