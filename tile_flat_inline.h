#ifndef TILE_FLAT_INLINE_H
#define TILE_FLAT_INLINE_H
#include <stdint.h>
/* Same tile traversal as tile_flat[_pair], without a stack-call boundary.
 * Preconditions: count > 0, row in 0..7; paired destinations are even.
 * Early-clobber prevents the live color from sharing any modified operand. */
#ifdef __m68k__
static inline __attribute__((always_inline)) void
 tile_flat_inline(uint8_t *dst,int count,int row,uint32_t color) {
#if RENDER_STEP == 2
#define SPAN_STORE "move.w "
#else
#define SPAN_STORE "move.b "
#endif
#if SHORT_SPANS
 if(count<=3 && row+count<=8) {
  __asm__ volatile(
   SPAN_STORE "%[color],(%[dst])\n\t"
   "cmpi.w #1,%[count]\n\t"
   "beq 1f\n\t"
   SPAN_STORE "%[color],4(%[dst])\n\t"
   "cmpi.w #2,%[count]\n\t"
   "beq 1f\n\t"
   SPAN_STORE "%[color],8(%[dst])\n"
   "1:"
   : : [dst] "a"(dst),[count] "d"(count),[color] "d"(color)
   : "cc","memory");
  return;
 }
#endif
 __asm__ volatile(
  "tst.w %[row]\n\t"
  "beq 3f\n"
  "1:\n\t"
  SPAN_STORE "%[color],(%[dst])\n\t"
  "subq.w #1,%[count]\n\t"
  "beq 6f\n\t"
  "addq.w #1,%[row]\n\t"
  "cmpi.w #8,%[row]\n\t"
  "beq 2f\n\t"
  "addq.l #4,%[dst]\n\t"
  "bra 1b\n"
  "2:\n\t"
  "adda.w #612,%[dst]\n"
  "3:\n\t"
  "cmpi.w #8,%[count]\n\t"
  "blo 5f\n\t"
  SPAN_STORE "%[color],(%[dst])\n\t"
  SPAN_STORE "%[color],4(%[dst])\n\t"
  SPAN_STORE "%[color],8(%[dst])\n\t"
  SPAN_STORE "%[color],12(%[dst])\n\t"
  SPAN_STORE "%[color],16(%[dst])\n\t"
  SPAN_STORE "%[color],20(%[dst])\n\t"
  SPAN_STORE "%[color],24(%[dst])\n\t"
  SPAN_STORE "%[color],28(%[dst])\n\t"
  "subq.w #8,%[count]\n\t"
  "beq 6f\n\t"
  "adda.w #640,%[dst]\n\t"
  "bra 3b\n"
  "5:\n\t"
  SPAN_STORE "%[color],(%[dst])\n\t"
  "subq.w #1,%[count]\n\t"
  "beq 6f\n\t"
  "addq.l #4,%[dst]\n\t"
  "bra 5b\n"
  "6:"
  : [dst] "+&a"(dst),[count] "+&d"(count),[row] "+&d"(row)
  : [color] "d"(color)
  : "cc","memory");
#undef SPAN_STORE
}
#endif
#endif
