#pragma once
#include <stdint.h>
/* API 1.2. RGB565 values are native uint16_t, not byte-swapped SPI bytes. */
#define RUNTIME_RGB565(r,g,b) ((uint16_t)((((uint16_t)(r)&248U)<<8)|(((uint16_t)(g)&252U)<<3)|((uint16_t)(b)>>3)))
#define DISPLAY_OK 0
#define DISPLAY_ERROR (-1)
#define DISPLAY_INVALID (-2)
#define DISPLAY_STOPPED (-3)
#define DISPLAY_TEXT_TRANSPARENT 1U
#define DISPLAY_TEXT_WRAP 2U
#define DISPLAY_TEXT_MAX 1024U

typedef struct { uint16_t width, height, glyph_width, glyph_height; } RuntimeDisplayInfo;
/* API 1.11 streaming regions are entirely on-screen (no clipping).
 * Native RGB565 buffer lease is valid only until submit/end. Do not retain,
 * read or modify it afterward. Fill every pixel in the submitted rows.
 * Only the App entry task may use this API; one session and lease at a time.
 * Acquire exposes the free half of Runtime's double buffer; submit queues
 * DMA and returns before completion. End drains DMA and releases all leases,
 * including unsubmitted rows. Legacy draw/fill, standby and App return also
 * end a session. Nonzero result never grants a lease; submit errors may end
 * the session. End is idempotent and must be called on early exit. */
typedef struct {int16_t x,y;uint16_t width,height;uint32_t reserved;} RuntimeDisplayRegion;
typedef struct {
 uint16_t *pixels;
 uint32_t token,stride,rows,count;
} RuntimeDisplayBuffer;
typedef enum {
 DISPLAY_PIXEL=0, DISPLAY_LINE, DISPLAY_RECT, DISPLAY_FILL_RECT,
 DISPLAY_CIRCLE, DISPLAY_FILL_CIRCLE, DISPLAY_BITMAP, DISPLAY_TEXT
} RuntimeDisplayOp;
/* Legacy draw calls are synchronous; pointers borrowed only until return. Coordinates may be
 * negative and are clipped. Zero-sized rectangles/bitmaps are no-ops. */
typedef struct {
 uint32_t op;
 int16_t x, y;
 uint16_t color;
 uint16_t reserved; /* must be zero */
 union {
  struct {int16_t x, y;} line; /* inclusive endpoint */
  struct {uint16_t width, height;} rect;
  struct {uint16_t radius;} circle;
  struct {
   const uint16_t *pixels;
   uint32_t count; /* accessible uint16_t elements, including row padding */
   uint16_t width, height, stride; /* stride in pixels, >= width */
  } bitmap;
  struct {
   const char *bytes;
   uint32_t length; /* explicit byte length, <= DISPLAY_TEXT_MAX; no NUL needed */
   uint16_t background;
   uint8_t scale; /* 1..8, cell 6x12 scaled by this factor */
   uint8_t flags; /* TRANSPARENT | WRAP; otherwise opaque and no auto wrap */
  } text;
 } data;
} RuntimeDisplayDraw;
/* Printable ASCII 0x20..0x7e. Other bytes render '?', except LF, CR and TAB
 * (next four-cell tab stop). LF resets x to the original x; WRAP uses the same
 * left margin. Clipping does not change text advancement. */
