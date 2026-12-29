#ifndef PROFILE_CLOCK_H
#define PROFILE_CLOCK_H
#include <stdint.h>
/* NTSC non-interlaced 224-line mode: raw V runs 00..EA,E5..FF.
 * E5..EA aliases six physical lines. Choosing the first occurrence and
 * enforcing monotonicity bounds that ambiguity to six scanlines; this is
 * diagnostic scanline timing, not a cycle counter. Epoch begins at VBlank. */
static inline uint32_t profile_ntsc_stamp(uint32_t frame,unsigned raw) {
 unsigned line=raw<224?raw+38:raw-224;
 if(raw>234) line+=6;
 return frame*262u+line;
}
static inline uint32_t profile_clock_monotonic(uint32_t previous,uint32_t next) {
 return (int32_t)(next-previous)<0?previous:next;
}
#if PROFILE_STAGES == 3
#if defined(RENDER_TEST_REFERENCE) || defined(PROFILE_CLOCK_TEST)
extern volatile uint32_t vblank_counter;
static inline uint32_t profile_clock_now(void) { return vblank_counter; }
#else
uint32_t profile_clock_now(void);
#endif
#else
#define profile_clock_now() (vblank_counter)
#endif
#endif
