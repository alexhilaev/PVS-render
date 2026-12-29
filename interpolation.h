#ifndef INTERPOLATION_H
#define INTERPOLATION_H
#include "fixed_math.h"
/* Q28 reciprocals of Q8 screen widths. Frustum clipping bounds widths to
 * 1..80*256; inverse endpoint differences are in -65535..65535. */
#define SCREEN_WIDTH_LIMIT (80u*256u)
extern const uint32_t screen_width_inverse[SCREEN_WIDTH_LIMIT+1];
/* Exactly delta*4096/width, truncated toward zero. Smaller quotients use
 * the general Q32 reciprocal table; larger ones use the specialized Q28 path.
 * Preconditions: |delta| <= 65535 and 1 <= width <= SCREEN_WIDTH_LIMIT. */
static inline int32_t inverse_depth_step(int32_t delta,unsigned width) {
 uint32_t magnitude=delta<0?0u-(uint32_t)delta:(uint32_t)delta;
 uint32_t numerator=magnitude<<12,q;
 if(width==1) q=numerator;
 else if((numerator>>16)<width) q=div_u32(numerator,width);
 else {
  uint32_t reciprocal=screen_width_inverse[width];
  /* (magnitude * reciprocal) >> 16, without a 64-bit multiply. */
  q=mul_u16((uint16_t)magnitude,(uint16_t)(reciprocal>>16))
    +(mul_u16((uint16_t)magnitude,(uint16_t)reciprocal)>>16);
  /* floor(2^28/width) underestimates the quotient by at most one:
   * magnitude/65536 < 1. q*width <= numerator, so it cannot overflow. */
  uint32_t product=mul_u16((uint16_t)q,(uint16_t)width)
    +(mul_u16((uint16_t)(q>>16),(uint16_t)width)<<16);
  if(numerator-product>=width) ++q;
 }
 return delta<0?-(int32_t)q:(int32_t)q;
}
#endif
