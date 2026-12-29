#ifndef VISIBILITY_H
#define VISIBILITY_H
#include "map_format.h"
#include "render_config.h"
#include "fixed_math.h"
/* Nearest point of a conservative AABB, not its center. Reject axis
 * distances first so the squared sum fits signed 32 bits and MULS words. */
static inline int bounds_in_range(const MapBounds *b,int x,int y) {
#if RENDER_DISTANCE
 int dx=x<b->minx?b->minx-x:x>b->maxx?x-b->maxx:0;
 int dy=y<b->miny?b->miny-y:y>b->maxy?y-b->maxy:0;
 if(dx>RENDER_DISTANCE || dy>RENDER_DISTANCE) return 0;
 return mul_s16(dx,dx)+mul_s16(dy,dy)<=(int32_t)RENDER_DISTANCE*RENDER_DISTANCE;
#else
 (void)b; (void)x; (void)y;
 return 1;
#endif
}
#endif
