#include "render_profile.h"
#if PROFILE_STAGES == 3 && !defined(RENDER_TEST_REFERENCE)
/* No status-port reads: those acknowledge interrupts and could disturb the
 * existing VBlank/margin-blanking handlers. No extra interrupt source. */
uint32_t profile_clock_now(void) {
 static uint32_t last;
 uint32_t before,after,stamp;
 unsigned raw;
 do {
  before=vblank_counter;
  raw=*(volatile uint8_t *)0xC00008;
  after=vblank_counter;
 } while(before!=after);
 if(*(volatile uint8_t *)0xA10001&0x40) {
  /* PAL's V-counter aliases a much longer range. Do not present an
   * ambiguous raw reading as a precise timer: coarse scanline units only. */
  stamp=before*313u;
 } else stamp=profile_ntsc_stamp(before,raw);
 last=profile_clock_monotonic(last,stamp);
 return last;
}
#endif
