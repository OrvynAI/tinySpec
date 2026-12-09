#ifndef SHSE_UV_CALIBRATION_H
#define SHSE_UV_CALIBRATION_H
#include <stdint.h>
/* SHSE-UV daylight, four conditions on 2026-12-01; experimental.
 * 18x/400ms-equivalent counts; observed medians 6467..11500.
 * Extrapolate outside observed samples; clamp negative UVI to zero.
 * Return 0 only for invalid exposure/raw data. Extrapolation is unvalidated. */
static inline int shse_uv_tenths(uint32_t raw,uint32_t gain_milli,uint32_t integration_us,unsigned *tenths)
{
 if(!gain_milli || !integration_us || raw>0xfffffU)return 0;
 if(gain_milli%1000U || integration_us%1000U)return 0;
 unsigned gain=gain_milli/1000U,ms=integration_us/1000U;
 if(gain>18U || ms>400U || !gain || !ms)return 0;
 unsigned exposure=gain*ms;
 if(7200U%exposure)return 0;
 unsigned ratio=7200U/exposure;
 uint64_t counts=(uint64_t)raw*ratio;
 /* Fixed point; guard the negative intercept before unsigned subtraction. */
 uint64_t scaled=counts*792957262U;
 *tenths=0;
 if(scaled<=4531311458461ULL)return 1;
 uint64_t value=scaled-4531311458461ULL+50000000000ULL;
 /* Bounded division without a 64-bit division runtime dependency. The largest
  * supported raw/exposure yields fewer than 2^26 tenths. */
 for(unsigned bit=1U<<26;bit;bit>>=1) {
  uint64_t step=(uint64_t)bit*100000000000ULL;
  if(value>=step){value-=step;*tenths|=bit;}
 }
 return 1;
}
#endif
