#ifndef STAIR_KERNEL_H
#define STAIR_KERNEL_H
#include "edge_tracer.h"
#ifndef STAIR_KERNEL
#define STAIR_KERNEL 0
#endif
#ifndef SOLID_KERNEL
#define SOLID_KERNEL 0
#endif
/* Fixed m68k ABI shared with stair_kernel.S. Local state, never self-modified
 * ROM. The caller proves unsaturated inverse depths and count >= 4. */
typedef struct {
 EdgeTracer ceiling,floor,riser;
 int16_t *top,*bottom;
 uint8_t *column;
 uint16_t count,fraction,remainder,floor_color,shade;
 uint16_t pixels,columns,closed;
 int16_t saved_bottom,saved_floor;
} StairKernel;
#if defined(__m68k__)
#include <stddef.h>
_Static_assert(sizeof(EdgeTracer)==16,"tracer ABI");
_Static_assert(offsetof(StairKernel,top)==48,"kernel pointer ABI");
_Static_assert(offsetof(StairKernel,count)==60,"kernel scalar ABI");
_Static_assert(offsetof(StairKernel,saved_floor)==78,"kernel scratch ABI");
extern void stair_kernel(StairKernel *);
extern void solid_kernel(StairKernel *);
#endif
#endif
