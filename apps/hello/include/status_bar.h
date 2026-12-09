#pragma once
#include "runtime_api.h"
/* Cached radio ownership only; drawing never queries or opens a radio. */
void status_bar_wifi(const RuntimeApi *,int opened,int linked);
void status_bar_bluetooth(const RuntimeApi *,int opened,int linked);
