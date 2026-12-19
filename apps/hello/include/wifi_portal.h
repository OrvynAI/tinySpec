#pragma once
#include <stdint.h>
#include "runtime_settings.h"
#define WIFI_PORTAL_FORM_TAIL (sizeof(RuntimeSettings)-32U+4U)
/* Parses a bounded, complete HTTP request. No allocation or libc dependency.
 * Return: 0=incomplete, 1=page,2=credentials,3=scan results,4=start scan,5=live,6=status,
 * 7=CSS,8=JS,9=recorder status,10=config,11=read row,12=settings,
 * 13=save settings,14=reset settings,15=start recorder; negative=HTTP error.
 * Recorder POSTs reuse output arrays for validated decimal fields.
 * Route13 packs validated RuntimeSettings across the two output arrays, with optional IR and extended page preferences. */
int wifi_portal_parse(const char *bytes,uint32_t size,uint8_t ssid[32],uint32_t *ssid_len,
                      uint8_t password[WIFI_PORTAL_FORM_TAIL],uint32_t *password_len);
extern const char wifi_portal_page[],wifi_portal_css[],wifi_portal_js[];

extern const uint32_t wifi_portal_css_size,wifi_portal_js_size; /* gzip bytes; may contain NUL */
