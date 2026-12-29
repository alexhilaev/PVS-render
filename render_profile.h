#ifndef RENDER_PROFILE_H
#define RENDER_PROFILE_H
#include <stdint.h>
#include "profile_clock.h"
#ifndef PROFILE_STAGES
#define PROFILE_STAGES 0
#endif
#if PROFILE_STAGES < 0 || PROFILE_STAGES > 3
#error PROFILE_STAGES must be 0, 1, 2 or 3
#endif
#if PROFILE_STAGES
extern volatile uint32_t vblank_counter;
extern volatile uint32_t raster_ticks,geometry_ticks;
#endif
#if PROFILE_STAGES >= 2
/* Segment/block time includes its child spans. At render completion subtract
 * those spans once to obtain exclusive geometry/column-control time. */
extern volatile uint32_t surface_ticks,traversal_ticks,flat_ticks,wall_ticks;
#define PROFILE_SPAN_BEGIN uint32_t profile_span_start=profile_clock_now()
#define PROFILE_SPAN_END(counter) ((counter)+=profile_clock_now()-profile_span_start)
#else
#define PROFILE_SPAN_BEGIN
#define PROFILE_SPAN_END(counter) ((void)0)
#endif
#if PROFILE_STAGES == 3
extern volatile uint32_t transform_ticks,clipping_ticks,projection_ticks,column_ticks;
extern volatile uint32_t *profile_geometry_counter;
extern uint32_t profile_geometry_start;
/* Scopes cannot nest: one segment, whole block, or final void fill at a time.
 * Markers outside a scope (e.g. direct oracle calls) do nothing. Early returns
 * are flushed by the caller's scope end, not by individual geometry branches. */
static inline void profile_geometry_begin(volatile uint32_t *counter) {
 profile_geometry_counter=counter;
 profile_geometry_start=profile_clock_now();
}
static inline void profile_geometry_phase(volatile uint32_t *counter) {
 if(profile_geometry_counter) {
  uint32_t now=profile_clock_now();
  *profile_geometry_counter+=now-profile_geometry_start;
  profile_geometry_counter=counter;
  profile_geometry_start=now;
 }
}
static inline void profile_geometry_end(void) {
 profile_geometry_phase(0);
}
#define PROFILE_GEOMETRY_BEGIN(counter) profile_geometry_begin(&(counter))
#define PROFILE_GEOMETRY_PHASE(counter) profile_geometry_phase(&(counter))
#define PROFILE_GEOMETRY_END() profile_geometry_end()
#else
#define PROFILE_GEOMETRY_BEGIN(counter) ((void)0)
#define PROFILE_GEOMETRY_PHASE(counter) ((void)0)
#define PROFILE_GEOMETRY_END() ((void)0)
#endif
#endif
