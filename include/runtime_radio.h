#pragma once
#include <stdint.h>
#define RUNTIME_RADIO_WIFI 1U
#define RUNTIME_RADIO_BLE 2U
#define RUNTIME_RADIO_OK 0
#define RUNTIME_RADIO_ERROR (-1)
#define RUNTIME_RADIO_STOPPED (-2)
#define RUNTIME_RADIO_BUSY (-4)
/* Passive receive test: Wi-Fi count is APs; BLE count is advertisement reports
 * (duplicates possible). No connection, pairing or packet transmission API.
 * API 1.9 shares drivers with control sessions; returns BUSY if one is open.
 * strongest_rssi_dbm is -127 when no signal was received. */
typedef struct {
 uint32_t kind, count;
 int32_t strongest_rssi_dbm;
} RuntimeRadioScan;
