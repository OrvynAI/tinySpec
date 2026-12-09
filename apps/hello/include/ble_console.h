#pragma once
#include "runtime_api.h"
void ble_console_enter(const RuntimeApi *);
void ble_console_leave(const RuntimeApi *);
void ble_console_poll(const RuntimeApi *);
void ble_console_shutdown(const RuntimeApi *);
int ble_console_connected(void);
