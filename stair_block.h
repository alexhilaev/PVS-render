#ifndef STAIR_BLOCK_H
#define STAIR_BLOCK_H
#include "portal.h"
#ifndef STAIR_BLOCK
#define STAIR_BLOCK 0
#endif
/* Immutable frame state; no callbacks into the segment renderer. */
typedef struct {
 const MapRotation *rotations;
 int32_t camera_z,camera_u;
 int camera_x,camera_y,eye;
 unsigned swap_axes,negate_z,negate_u;
 int16_t *top,*bottom;
} StairBlockView;
extern uint32_t stair_block_calls,stair_block_columns,stair_block_surfaces;
#if STAIR_BLOCK
/* Fixed word-aligned ABI for the block's column-major 68000 executor. */
typedef struct {
 int32_t inv,step,ceiling,floor,upper,lower;
 int16_t lo,hi,next_x;
 uint16_t flags,shade,floor_color,touched;
 int16_t saved_ceiling,saved_floor;
 uint16_t saved_inverse;
} StairCommand;
typedef struct {
 StairCommand *commands;
 int16_t *top,*bottom;
 uint8_t *column;
 uint16_t first_x,last_x,count,pixels,columns,closed,segments,step_columns;
} StairBlockRaster;
#ifdef __m68k__
#include <stddef.h>
_Static_assert(sizeof(StairCommand)==44,"block command ABI");
_Static_assert(offsetof(StairCommand,saved_inverse)==42,"block scratch ABI");
_Static_assert(offsetof(StairBlockRaster,first_x)==16,"block raster ABI");
extern void stair_block_raster(StairBlockRaster *);
#endif
int draw_stair_block(unsigned packet,unsigned side,int unclipped,
                     const uint8_t *pvs,const StairBlockView *,unsigned *open);
#endif
#endif
