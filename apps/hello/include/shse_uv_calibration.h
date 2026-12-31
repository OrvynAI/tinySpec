#ifndef SHSE_UV_CALIBRATION_H
#define SHSE_UV_CALIBRATION_H
#include <stdint.h>
/* SHSE-UV daylight, four conditions on 2026-12-01; experimental.
 * 18x/400ms-equivalent counts; observed medians 6467..11500.
 * Extrapolate outside observed samples; clamp negative UVI to zero.
 * Return 0 for invalid exposure/raw/factor data or arithmetic overflow. Extrapolation is unvalidated. */
static inline int shse_uv_tenths_calibrated(uint32_t raw,uint32_t gain_milli,uint32_t integration_us,uint32_t factor,unsigned *tenths)
{
 if(factor<4096U || factor>1048576U)return 0;
 if(!gain_milli || !integration_us || raw>0xfffffU)return 0;
 if(gain_milli%1000U || integration_us%1000U)return 0;
 unsigned gain=gain_milli/1000U,ms=integration_us/1000U;
 if(gain>18U || ms>400U || !gain || !ms)return 0;
 unsigned exposure=gain*ms;
 if(7200U%exposure)return 0;
 unsigned ratio=7200U/exposure;
 uint64_t counts=(uint64_t)raw*ratio;
 /* Retain fractional normalized counts through the Q16 multiplication. */
 uint64_t response=counts*factor;
 uint64_t fraction=((response&65535U)*792957262U)>>16;
 if((response>>16)>UINT64_MAX/792957262U-1U)return 0;
 /* Fixed point; guard the negative intercept before unsigned subtraction. */
 uint64_t scaled=(response>>16)*792957262U+fraction;
 *tenths=0;
 if(scaled<=4531311458461ULL)return 1;
 uint64_t value=scaled-4531311458461ULL+50000000000ULL;
 /* Scaled response fits uint64; dividing by 1e11 needs at most 28 bits.
  * Keep every trial product inside uint64, without a division helper. */
 for(unsigned bit=1U<<27;bit;bit>>=1) {
  uint64_t step=(uint64_t)bit*100000000000ULL;
  if(value>=step){value-=step;*tenths|=bit;}
 }
 return 1;
}
static inline int shse_uv_tenths(uint32_t raw,uint32_t gain_milli,uint32_t integration_us,unsigned *tenths)
{return shse_uv_tenths_calibrated(raw,gain_milli,integration_us,65536U,tenths);}
#endif
