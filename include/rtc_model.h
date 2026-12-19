#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RTC_MIN_EPOCH_MS INT64_C(1577836800000)
#define RTC_MAX_EPOCH_MS INT64_C(4102444800000)
#define RTC_INITIAL_PPM 10000
#define RTC_REFERENCE_LIMIT_PPM 1000U
#define RTC_REFERENCE_MARGIN_MS 50U
#define RTC_MIN_TRAIN_MS INT64_C(600000)
#define RTC_MIN_ERROR_SAMPLES 3U
#define RTC_OFFSET_UNKNOWN INT64_MIN
#define RTC_STATE_VERSION 1U
#define RTC_SOURCES 63U
#define RTC_APP_BOOT_SCREEN 32U
#define RTC_DEFAULT_INTERVAL 86400U
#define RTC_MAX_INTERVAL 2592000U
#define RTC_DEFAULT_TZ_MIN 480
#define RTC_MIN_TZ_MIN (-720)
#define RTC_MAX_TZ_MIN 840
#define RTC_CLOCK_TEXT_SIZE 24U /* "YYYY-MM-DD Www HH:MM:SS\0" */

typedef struct {
 int64_t last_ms, offset_ms;
 int64_t training_elapsed_ms, training_offset_ms;
 uint32_t training_uncertainty_ms;
 uint32_t uncertainty_ms, samples;
 int32_t drift_ppm;
 uint32_t residual_ppm;
 uint32_t source;
} rtc_model_t;

typedef struct {
 uint32_t version, sources, interval;
 rtc_model_t model;
} rtc_state_t;

static inline int64_t rtc_abs(int64_t value) { return value < 0 ? -value : value; }
static inline bool rtc_valid(int64_t ms) { return ms >= RTC_MIN_EPOCH_MS && ms < RTC_MAX_EPOCH_MS; }
static inline bool rtc_tz_valid(int32_t offset_min)
{ return offset_min >= RTC_MIN_TZ_MIN && offset_min <= RTC_MAX_TZ_MIN; }
/* A negative training interval encodes an install-time clock anchor.
 * Keep the persisted layout and the last recorded synchronization intact. */
static inline int64_t rtc_model_anchor(const rtc_model_t *model)
{
 if (model->training_elapsed_ms <= -RTC_MIN_EPOCH_MS &&
     model->training_elapsed_ms > -RTC_MAX_EPOCH_MS)
  return -model->training_elapsed_ms;
 return model->last_ms;
}

static inline bool rtc_model_valid(const rtc_model_t *model, int64_t raw)
{ return rtc_valid(raw) && rtc_valid(rtc_model_anchor(model)) && raw >= rtc_model_anchor(model); }
static inline bool rtc_state_valid(const rtc_state_t *s)
{
 return s && s->version == RTC_STATE_VERSION && !(s->sources & ~RTC_SOURCES) &&
        s->interval >= 60 && s->interval <= RTC_MAX_INTERVAL &&
        rtc_abs(s->model.drift_ppm) <= RTC_INITIAL_PPM && s->model.residual_ppm <= 100000;
}

static inline int64_t rtc_model_correction(const rtc_model_t *model, int64_t raw)
{ return (raw - rtc_model_anchor(model)) * model->drift_ppm / (1000000 + model->drift_ppm); }

/* A fresh reference must agree with the elapsed RTC time within the
 * accumulated rate allowance and both references' timing uncertainty. */
static inline bool rtc_model_reference_plausible(const rtc_model_t *model, int64_t raw,
                                                  int64_t reference, uint32_t uncertainty)
{
 if (!rtc_model_valid(model, raw)) return true;
 uint32_t ppm = RTC_REFERENCE_LIMIT_PPM;
 if (model->samples >= RTC_MIN_ERROR_SAMPLES) {
  uint32_t learned_margin = 3 * model->residual_ppm + 100;
  if (learned_margin < ppm) ppm = learned_margin;
 }
 int64_t elapsed = raw - rtc_model_anchor(model);
 int64_t allowance = (int64_t)uncertainty + model->uncertainty_ms + RTC_REFERENCE_MARGIN_MS +
                     elapsed * ppm / 1000000;
 int64_t corrected = raw - rtc_model_correction(model, raw);
 return rtc_abs(corrected - reference) <= allowance;
}

/* Positive drift means the device runs fast. Each accepted reference resets the
 * raw clock, so the next pre-adjustment offset directly measures accumulated drift. */
static inline bool rtc_model_observe(rtc_model_t *model, int64_t raw, int64_t reference,
                                     uint32_t uncertainty, uint32_t source)
{
 if (!rtc_model_reference_plausible(model, raw, reference, uncertainty)) return false;
 int64_t elapsed = reference - model->last_ms;
 bool known = rtc_model_valid(model, raw);
 int64_t offset = known ? raw - reference : RTC_OFFSET_UNKNOWN;
 if (model->training_elapsed_ms < 0) {
  model->training_elapsed_ms = model->training_offset_ms = 0;
 } else if (known) {
  if (elapsed > 0 && source == model->source) {
   /* Accumulate short same-source intervals: intermediate time corrections
    * telescope, so only the endpoint uncertainties enter the rate estimate. */
   if (!model->training_elapsed_ms) model->training_uncertainty_ms = model->uncertainty_ms;
   model->training_elapsed_ms += elapsed;
   model->training_offset_ms += offset;
   int64_t uncertainty_scaled = ((int64_t)uncertainty + model->training_uncertainty_ms) * 1000000;
   if (model->training_elapsed_ms >= RTC_MIN_TRAIN_MS &&
       uncertainty_scaled < model->training_elapsed_ms * RTC_REFERENCE_LIMIT_PPM) {
    int64_t rate = model->training_offset_ms * 1000000 / model->training_elapsed_ms;
    uint32_t noise = (uint32_t)(uncertainty_scaled / model->training_elapsed_ms);
    if (rtc_abs(rate) <= RTC_REFERENCE_LIMIT_PPM) {
     int32_t observed = (int32_t)rate;
     uint32_t residual = (uint32_t)rtc_abs((int64_t)observed - model->drift_ppm) + noise;
     if (!model->samples) {
      model->drift_ppm = observed;
      model->residual_ppm = noise + 100;
     } else {
      model->drift_ppm = (3 * model->drift_ppm + observed) / 4;
      model->residual_ppm = (3 * model->residual_ppm + residual) / 4;
     }
     if (model->samples < UINT32_MAX) model->samples++;
    }
    model->training_elapsed_ms = model->training_offset_ms = 0;
   }
  } else {
   model->training_elapsed_ms = model->training_offset_ms = 0;
  }
 } else if (model->last_ms) {
  model->samples = 0;
  model->drift_ppm = 0;
  model->residual_ppm = RTC_INITIAL_PPM;
  model->training_elapsed_ms = model->training_offset_ms = 0;
 }
 model->last_ms = reference;
 model->offset_ms = offset;
 model->uncertainty_ms = uncertainty;
 model->source = source;
 return true;
}

static inline uint32_t rtc_model_error(const rtc_model_t *model, int64_t raw)
{
 if (model->training_elapsed_ms < 0 || model->samples < RTC_MIN_ERROR_SAMPLES) return UINT32_MAX;
 uint32_t ppm = model->residual_ppm + 100;
 int64_t error = model->uncertainty_ms + (raw - rtc_model_anchor(model)) * ppm / 1000000;
 return error > UINT32_MAX ? UINT32_MAX : (uint32_t)error;
}

/* RTC service schedules NTP in microseconds to avoid lwIP's roughly 12-day
 * maximum timeout. Zero means that this source has yet to synchronize. */
static inline bool rtc_ntp_due(int64_t now_us, int64_t last_us, uint32_t interval_s)
{ return !last_us || now_us-last_us >= (int64_t)interval_s*1000000; }

static inline bool rtc_model_due(const rtc_model_t *model, int64_t raw, uint32_t interval_s)
{ return !rtc_model_valid(model, raw) || !rtc_valid(model->last_ms) || raw < model->last_ms ||
        raw - model->last_ms >= (int64_t)interval_s * 1000; }

static inline bool rtc_resolve_utc_ms(const rtc_model_t *model, bool has_model,
                                      int64_t raw_ms, int64_t *utc_ms)
{
 if (!utc_ms) return false;
 int64_t corrected = raw_ms;
 if (has_model) {
  if (!model || !rtc_model_valid(model, raw_ms)) return false;
  corrected = raw_ms - rtc_model_correction(model, raw_ms);
 }
 if (!rtc_valid(corrected)) return false;
 *utc_ms = corrected;
 return true;
}

typedef struct {
 uint16_t year;
 uint8_t month, day, wday, hour, minute, second;
} rtc_calendar_t;

/* Exact division by 1000 without 64-bit libgcc helpers (for freestanding RV32 apps). */
static inline uint32_t rtc_u64_div1000(uint64_t value, uint32_t *rem)
{
 uint64_t q = 0, r = 0;
 for (int i = 42; i >= 0; i--) {
  r = (r << 1) | ((value >> i) & 1U);
  if (r >= 1000U) { r -= 1000U; q |= UINT64_C(1) << i; }
 }
 if (rem) *rem = (uint32_t)r;
 return (uint32_t)q;
}

static inline bool rtc_decode_local(int64_t utc_ms, int32_t tz_min, rtc_calendar_t *out)
{
 if (!out || !rtc_valid(utc_ms) || !rtc_tz_valid(tz_min)) return false;
 uint32_t utc_s = rtc_u64_div1000((uint64_t)utc_ms, NULL);
 uint32_t local_s = (uint32_t)((int64_t)utc_s + (int64_t)tz_min * 60);
 uint32_t days = local_s / 86400U;
 uint32_t tod = local_s % 86400U;
 uint32_t z = days + 719468U;
 uint32_t era = z / 146097U;
 unsigned doe = (unsigned)(z - era * 146097U);
 unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
 unsigned year = (unsigned)(yoe + era * 400U);
 unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
 unsigned mp = (5 * doy + 2) / 153;
 unsigned day = doy - (153 * mp + 2) / 5 + 1;
 unsigned month = mp < 10 ? mp + 3 : mp - 9;
 if (month <= 2) year++;
 out->year = (uint16_t)year;
 out->month = (uint8_t)month;
 out->day = (uint8_t)day;
 out->wday = (uint8_t)((days + 4U) % 7U);
 out->hour = (uint8_t)(tod / 3600U);
 out->minute = (uint8_t)((tod % 3600U) / 60U);
 out->second = (uint8_t)(tod % 60U);
 return true;
}

/* Format valid UTC milliseconds with signed minute offset as "YYYY-MM-DD Www HH:MM:SS". */
static inline bool rtc_format_local(int64_t utc_ms, int32_t tz_min, char *out, size_t size)
{
 rtc_calendar_t cal;
 if (!out || size < RTC_CLOCK_TEXT_SIZE || !rtc_decode_local(utc_ms, tz_min, &cal)) return false;
 static const char wdays[7][3] = {
  {'S','u','n'},{'M','o','n'},{'T','u','e'},{'W','e','d'},
  {'T','h','u'},{'F','r','i'},{'S','a','t'}
 };
 out[0] = (char)('0' + (cal.year / 1000) % 10);
 out[1] = (char)('0' + (cal.year / 100) % 10);
 out[2] = (char)('0' + (cal.year / 10) % 10);
 out[3] = (char)('0' + cal.year % 10);
 out[4] = '-';
 out[5] = (char)('0' + cal.month / 10);
 out[6] = (char)('0' + cal.month % 10);
 out[7] = '-';
 out[8] = (char)('0' + cal.day / 10);
 out[9] = (char)('0' + cal.day % 10);
 out[10] = ' ';
 out[11] = wdays[cal.wday][0];
 out[12] = wdays[cal.wday][1];
 out[13] = wdays[cal.wday][2];
 out[14] = ' ';
 out[15] = (char)('0' + cal.hour / 10);
 out[16] = (char)('0' + cal.hour % 10);
 out[17] = ':';
 out[18] = (char)('0' + cal.minute / 10);
 out[19] = (char)('0' + cal.minute % 10);
 out[20] = ':';
 out[21] = (char)('0' + cal.second / 10);
 out[22] = (char)('0' + cal.second % 10);
 out[23] = '\0';
 return true;
}
