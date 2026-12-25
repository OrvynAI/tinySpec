#pragma once
#include "runtime_api.h"
/* Cached radio ownership; status polling never opens a radio. */
void status_bar_wifi(const RuntimeApi *,int opened,int linked);
void status_bar_bluetooth(const RuntimeApi *,int opened,int linked);
void status_bar_poll(const RuntimeApi *);
