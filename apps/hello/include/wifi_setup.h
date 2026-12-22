#pragma once
#include "runtime_api.h"
void wifi_setup_init(const RuntimeApi *api);
void wifi_setup_enter(const RuntimeApi *api);
void wifi_setup_connect_saved(const RuntimeApi *api);
void wifi_setup_leave(const RuntimeApi *api);
void wifi_setup_poll(const RuntimeApi *api);
void wifi_setup_suspend(const RuntimeApi *api);
void wifi_setup_shutdown(const RuntimeApi *api);
int wifi_setup_is_active(const RuntimeApi *api);
int wifi_setup_has_client(const RuntimeApi *api);
void wifi_setup_clear_client(void);
/* Dequeued only after the start response was sent in full. */
int wifi_setup_take_recorder_start(void);

void wifi_setup_reconnect_saved(const RuntimeApi *);
