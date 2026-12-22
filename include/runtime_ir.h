#pragma once
#include <stdint.h>
#define IR_HISTORY 64U
#define IR_INTEGRATION_US 2002U
#define IR_FULL_SCALE 720U
#define IR_READY 1U
#define IR_DETECTED 2U
#define IR_CLIPPED 4U
typedef struct {
 uint32_t timestamp_ms,flags,gain_milli,strength,background,peak,count;
 uint16_t history[IR_HISTORY]; /* Oldest to newest in the cached reading. */
} RuntimeIrReading;
/* Page preference encodes insertion index * 2 plus the hidden bit. */
#define IR_PAGE_DEFAULT 11 /* Hidden until enabled by the user; insertion index 5. */
#define IR_PAGE_PREF_MAX 21
