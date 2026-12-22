#ifndef FIXED_MATH_H
#define FIXED_MATH_H
#include <stdint.h>
/* Explicit instructions prevent GCC folding word products into __mulsi3. */
static inline uint32_t mul_u16(uint16_t a, uint16_t b) {
#ifdef __m68k__
    uint32_t r=a;
    __asm__("mulu.w %1,%0" : "+d"(r) : "d"(b) : "cc");
    return r;
#else
    return (uint32_t)a*b;
#endif
}
static inline int32_t mul_s16(int16_t a, int16_t b) {
#ifdef __m68k__
    int32_t r=a;
    __asm__("muls.w %1,%0" : "+d"(r) : "d"(b) : "cc");
    return r;
#else
    return (int32_t)a*b;
#endif
}
/* Exact, with overflow guards for DIVU's 16-bit quotient. d must be nonzero. */
static inline uint32_t div_u32(uint32_t n, uint32_t d) {
    if(d==65536u) return n>>16;
#ifdef __m68k__
    if(d<=65535u && (n>>16)<d) {
        __asm__("divu.w %1,%0" : "+d"(n) : "d"((uint16_t)d) : "cc");
        return (uint16_t)n;
    }
#endif
    return n/d;
}
/* Signed numerator, positive divisor, signed-32-bit representable quotient.
 * Keep the common projection path on the native 32/16 DIVU instruction. */
static inline int32_t div_s32_positive(int32_t n,uint32_t d) {
 uint32_t magnitude=n<0?0u-(uint32_t)n:(uint32_t)n;
 int32_t q=(int32_t)div_u32(magnitude,d);
 return n<0?(int32_t)(0u-(uint32_t)q):q;
}
/* Exact signed truncation for word-sized height * inverse / 65536.
 * Precondition: 0 <= inverse <= 65536 (the one-unit near plane). */
static inline int32_t height_product(int16_t scaled, uint32_t inverse) {
    uint16_t magnitude=scaled<0?(uint16_t)-scaled:(uint16_t)scaled;
    uint32_t q=inverse==65536u?magnitude:
        mul_u16(magnitude,(uint16_t)inverse)>>16;
    return scaled<0?-(int32_t)q:(int32_t)q;
}
#endif
