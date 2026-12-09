#pragma once
#include <stdint.h>
/* API 1.22. Read-only live snapshot of the single App Flash slot, bytes.
 * Free means logically outside the installed/reserved image, NOT erased or
 * allocated to the caller. This API grants no erase/write permission. */
#define RUNTIME_APP_FLASH_VALID 1U
#define RUNTIME_APP_FLASH_RUNNING 2U
#define RUNTIME_APP_FLASH_INSTALLING 4U
#define RUNTIME_APP_FLASH_UNKNOWN 8U
#define RUNTIME_FLASH_INVALID (-1)
#define RUNTIME_FLASH_UNAVAILABLE (-2)
#define RUNTIME_FLASH_BUSY (-6)
typedef struct {
 uint32_t total_bytes;       /* App tail only; excludes Runtime and NVS. */
 uint32_t image_bytes;       /* Image extent, including package padding/data. */
 uint32_t reserved_bytes;    /* Image extent rounded UP to MMU page alignment. */
 uint32_t free_bytes;        /* total - reserved; zero when extent is unknown. */
 uint32_t free_offset;       /* Absolute Flash byte offset, NOT a CPU pointer. */
 uint32_t alignment_bytes;   /* MMU page size, currently 64 KiB. */
 uint32_t flags;
 uint32_t image_crc;        /* API 1.23: installed package CRC; log ownership tag. */
} RuntimeAppFlashInfo;
/* During install, image_bytes=max(previous image extent,target package size),
 * not received progress. Invalid images with known sizes remain reserved.
 * UNKNOWN conservatively reserves the whole slot. No erased-byte scanning.
 * A removed/uninstalled App has image_bytes=0; stale Flash bytes may remain.
 * Nonzero return leaves output unchanged. */
