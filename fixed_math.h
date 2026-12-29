#ifndef FIXED_MATH_H
#define FIXED_MATH_H
#include <stdint.h>
/* Branchless truncation toward zero by 2^shift (1 <= shift <= 30).
 * GCC on our host and m68k targets uses arithmetic signed right shifts.
 * The bias preserves C division semantics for negative nonmultiples. */
static inline int32_t trunc_shift_s32(int32_t n,unsigned shift) {
    uint32_t mask=(1u<<shift)-1u;
    return (n+(int32_t)((uint32_t)(n>>31)&mask))>>shift;
}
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
/* floor(2^32/d), for 2 <= d <= 65535; entries 0/1 are sentinels. */
extern const uint32_t divisor_inverse[65536];
/* Exact high half of a word-decomposed 32x32 product, no 64-bit helper. */
static inline uint32_t multiply_high_u32(uint32_t a,uint32_t b) {
 uint32_t ll=mul_u16((uint16_t)a,(uint16_t)b);
 uint32_t lh=mul_u16((uint16_t)a,(uint16_t)(b>>16));
 uint32_t hl=mul_u16((uint16_t)(a>>16),(uint16_t)b);
 uint32_t hh=mul_u16((uint16_t)(a>>16),(uint16_t)(b>>16));
 uint32_t carry=(ll>>16)+(uint16_t)lh+(uint16_t)hl;
 return hh+(lh>>16)+(hl>>16)+(carry>>16);
}
/* Exact division for word-sized divisors. Reciprocal error is <1 quotient
 * unit, so one remainder correction suffices. d must be nonzero. */
static inline uint32_t div_u32(uint32_t n, uint32_t d) {
    if(d==1u) return n;
    if(d==65536u) return n>>16;
    if(d<=65535u) {
        uint32_t q=multiply_high_u32(n,divisor_inverse[d]);
        uint32_t product=mul_u16((uint16_t)q,(uint16_t)d)
            +(mul_u16((uint16_t)(q>>16),(uint16_t)d)<<16);
        return q+(n-product>=d);
    }
    return n/d;
}
/* Signed numerator, positive divisor, signed-32-bit representable quotient.
 * Word-sized divisors use the exact ROM reciprocal path above. */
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
