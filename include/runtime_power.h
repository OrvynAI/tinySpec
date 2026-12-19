#pragma once
#include <stdint.h>
#define RUNTIME_POWER_USB 1U
#define RUNTIME_POWER_CHARGING 2U
#define RUNTIME_POWER_ESTIMATED 4U
#define RUNTIME_POWER_BATTERY_VALID 8U
/* API 1.14: receiving USB host SOF packets; independent of VBUS/charging.
 * No serial port open is required. USB bus suspend clears this status. */
#define RUNTIME_POWER_USB_HOST 16U
/* Optional status bits: capability is explicit; RX means bytes received in the
 * last 3s, never a claim that an idle host serial port is open. */
#define RUNTIME_POWER_SERIAL_STATUS 32U
#define RUNTIME_POWER_SERIAL_RX 64U
/* Single 4.2V Li-ion. percentage is a voltage-curve estimate, not coulomb
 * counting. UINT32_MAX means unavailable. CHARGING requires VBUS and CHRG_N.
 * Runtime refreshes this cache at 1Hz; timestamp_ms is the sample time, not
 * the App read time. Reading power does not start ADC conversions. */
typedef struct {
 uint32_t timestamp_ms,battery_mv,percentage,flags;
 /* API 1.36: battery NTC in millidegrees Celsius; INT32_MIN if unavailable. */
 int32_t battery_temp_mc;
} RuntimePowerReading;
