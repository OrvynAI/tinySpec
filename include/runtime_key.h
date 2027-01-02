#pragma once
#include <stdint.h>
/* API 1.58. Runtime owns physical sampling, debounce and gesture recognition.
 * `at` is recognition time in wrapping milliseconds. Consumers execute actions
 * on their own task; the sampler never invokes an App or paints a display. */
#define RUNTIME_KEY_DOWN 1U
#define RUNTIME_KEY_MORE 2U
#define RUNTIME_KEY_SYNC 4U
#define RUNTIME_KEY_BUSY 8U
#define RUNTIME_KEY_COMBO 16U
#define RUNTIME_KEY_VALID 32U
#define RUNTIME_KEY_READ 0U
#define RUNTIME_KEY_RESET 1U
/* Glass policy: immediate single on release, 450 ms multi-click window.
 * Default: single/double settle after 350 ms. Both: follow-up hold starts
 * within 650 ms, long=800 ms, click+hold=1500 ms. BASIC disables combos. */
#define RUNTIME_KEY_GLASS 0x100U
#define RUNTIME_KEY_BASIC 0x200U
#define RUNTIME_KEY_NONE 0U
#define RUNTIME_KEY_PRESS 1U
#define RUNTIME_KEY_RELEASE 2U
#define RUNTIME_KEY_CLICK 3U
#define RUNTIME_KEY_DOUBLE 4U
#define RUNTIME_KEY_TRIPLE 5U
#define RUNTIME_KEY_LONG 6U
#define RUNTIME_KEY_STANDBY 7U
typedef struct { uint32_t at,gesture,flags; } RuntimeKeyEvent;
