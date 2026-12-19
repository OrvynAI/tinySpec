#pragma once
#include "runtime_sensor.h"
/* API 1.23. Runtime owns RAM and a circular log in unused App Flash.
 * No wall clock: batch boot_id + first_slot_ms + row*interval_s*1000
 * identify nominal scheduled time, including light sleep. Actual acquisition jitter is not stored.
 * Power loss may discard the pending RAM batch. Settings persist separately. */
#define RECORDER_STATUS 0U
#define RECORDER_CONFIGURE 1U
#define RECORDER_RUN 2U
#define RECORDER_READ 3U
/* API 1.54: device-side PPFD sessions, fixed one-minute cadence. */
#define RECORDER_PLANT_RUN 4U
#define RECORDER_PLANT_READ 5U
#define RECORDER_PLANT_LATEST 6U
#define RECORDER_PLANT_INTERVAL 60U
#define RECORDER_PLANT_HISTORY 36U
#define RECORDER_BATCH_MAX 8U
#define RECORDER_INTERVAL_DEFAULT 30U
/* RUN and PLANT_RUN block cooperatively until key/VBUS/STOP/error. Timer wakes never init LCD.
 * PLANT_RUN is also queued via public command 0x82 on battery power.
 * It measures immediately and then every 60 seconds; each valid row
 * is committed before sleep. PLANT_READ shares READ cursor semantics.
 * Returns 0 key, 1 VBUS, 2 STOP; negative error. Must close Wi-Fi/BLE first.
 * READ uses batch=chronological sector ordinal, row=byte cursor (0 for first).
 * Follow next_batch/next_row until done; each response contains <=8 frames.
 * New App installation may overwrite records; changed image CRC resets the log. */
typedef struct {
 uint32_t op,interval_s,flush_samples,batch,row;
} RuntimeRecorderRequest;
/* Exact on-flash payload: the 18 TCS3448 raw 16-bit slots in sensor order.
 * No per-frame timestamps, gain, battery, errors or LTR390 data. */
typedef struct { uint16_t channels[18]; } RuntimeRecorderRecord;
/* PLANT_READ returns the same sized payload as a spectrum row. Its batch
 * gain_milli is zero and boot_id identifies the PPFD recording session. LATEST returns
 * the latest session's most recent rows, newest first (row = history offset).
 * Decode with memcpy; dose is cumulative since session start in micromol/m².
 * The two 32-bit words avoid alignment changes in the existing wire ABI. */
typedef struct {
 uint32_t elapsed_s,ppfd_milli,dose_micro_lo,dose_micro_hi;
 uint32_t model_id,calibration_id,reserved[3];
} RuntimePlantRecord;
/* Shared by consecutive samples with identical interval/exposure/gain.
 * Failed/missed slots break the batch; they never become zero-valued samples. */
typedef struct {
 uint32_t boot_id,first_slot_ms,interval_s,gain_milli,integration_us;
} RuntimeRecorderBatchInfo;
typedef struct {
 uint32_t interval_s,flush_samples,batches,records,pending,capacity;
 uint32_t flash_offset,flash_bytes,retention_seconds;
 uint32_t next_batch,next_row,done,read_count;
 int32_t last_error;
 RuntimeRecorderBatchInfo batch_info;
 RuntimeRecorderRecord read_records[RECORDER_BATCH_MAX];
} RuntimeRecorderResponse;
