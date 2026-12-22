#ifndef PROJECTION_H
#define PROJECTION_H
#include "fixed_math.h"
/* Horizontal focal length is 40 logical samples, each two display pixels.
 * Vertical focal length must therefore be 80 display pixels. Keep the
 * intermediate height scale at 40 so the compiler's +/-1064 eye-relative
 * height range fits MULU's unsigned word input; shift by 15, not 16.
 * inverse is Q16 reciprocal world depth, saturated to 65535. */
static inline int project_vertical_scaled(int scaled,uint16_t inverse) {
 unsigned magnitude=scaled<0?(unsigned)-scaled:(unsigned)scaled;
 int q=(int)(mul_u16((uint16_t)magnitude,inverse)>>15);
 return HEIGHT/2+(scaled<0?q:-q);
}
#endif
