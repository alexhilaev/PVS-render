/* Whole-staircase executor. Geometry is prepared once; each column owns its
 * aperture across the complete ordered block. No draw_seg()/sector dispatch.
 * The old renderer remains independent and is the exact image oracle. */
#include "stair_block.h"
#include "render_profile.h"
#include "fixed_math.h"
#include "projection.h"
#include "interpolation.h"
#include "visibility.h"
#include "tile_flat_inline.h"
uint32_t stair_block_calls,stair_block_columns,stair_block_surfaces;
#if STAIR_BLOCK
extern const uint16_t depth_inverse[16385],tile_rows[112],tile_columns[80];
#ifdef RENDER_TEST_REFERENCE
extern unsigned long render_test_stair_columns;
unsigned long render_test_block_calls,render_test_block_columns;
#endif
#if PROFILE_STAGES == 1
extern volatile uint32_t vblank_counter,raster_ticks;
#endif
/* A command is an already-projected block surface, not a portal invocation.
 * inv corresponds to next_x; skipped/occluded columns are advanced lazily. */
typedef struct {
 int16_t u,z;
 int32_t screen;
 uint16_t inverse,ready;
} StairPoint;
static int bounded(int a,int lo,int hi) { return a<lo?lo:a>hi?hi:a; }
static void rotate_vertex(const StairBlockView *v,unsigned id,int *u,int *z) {
 const MapRotation *r=&v->rotations[id];
 int32_t rz=v->swap_axes?r->u:r->z,ru=v->swap_axes?r->z:r->u;
 if(v->negate_z) rz=-rz;
 if(v->negate_u) ru=-ru;
 *z=trunc_shift_s32(rz-v->camera_z,10);
 *u=trunc_shift_s32(ru-v->camera_u,10);
}
/* Deliberately the same Q4 clipping and rounding as the independent oracle. */
static int clip_edge(int *u,int *z,int *v,int *w,int a,int b) {
 int t;
 if(a<0 && b<0) return 0;
 if(a<0) {
  t=(int)div_u32((uint32_t)(-a)*4096,(unsigned)(b-a));
  *u+=trunc_shift_s32((int32_t)(*v-*u)*t,12);
  *z+=trunc_shift_s32((int32_t)(*w-*z)*t,12);
 } else if(b<0) {
  t=(int)div_u32((uint32_t)(-b)*4096,(unsigned)(a-b));
  *v+=trunc_shift_s32((int32_t)(*u-*v)*t,12);
  *w+=trunc_shift_s32((int32_t)(*z-*w)*t,12);
 }
 return 1;
}
/* Cache only unchanged endpoints. A clipped endpoint retains the oracle's
 * independently rounded Q4 intersection, never a reciprocal approximation. */
static int project_endpoint(StairPoint *p,int u,int z,int *inverse) {
 int original=u==p->u && z==p->z;
 if(original && p->ready) { *inverse=p->inverse; return p->screen; }
 int screen=bounded(40*256-div_s32_positive((int32_t)u*(40*256),(unsigned)z),0,WIDTH*256);
 *inverse=z<=16384?depth_inverse[z]:(int)div_u32(1048576,(unsigned)z);
 if(original) { p->screen=screen; p->inverse=(uint16_t)*inverse; p->ready=1; }
 return screen;
}
static int prepare(StairCommand *c,const MapStairSurface *s,
                   const StairBlockView *view,StairPoint *points,int unclipped) {
 int u=points[s->a].u,z=points[s->a].z;
 int v=points[s->b].u,w=points[s->b].z;
 if(z<1 && w<1) return 0;
 if(!(s->flags&MAP_STAIR_FACING)) {
  const MapSeg *seg=&map_segs[s->seg];
  const MapVertex *a=&map_vertices[seg->a],*b=&map_vertices[seg->b];
  if(mul_s16(b->x-a->x,view->camera_y-a->y)-
     mul_s16(b->y-a->y,view->camera_x-a->x)>=0) return 0;
 }
 PROFILE_GEOMETRY_PHASE(clipping_ticks);
 if(!unclipped) {
  if(!clip_edge(&u,&z,&v,&w,z-1,w-1) ||
     !clip_edge(&u,&z,&v,&w,z+u,w+v) ||
     !clip_edge(&u,&z,&v,&w,z-u,w-v)) return 0;
 }
 if(z<1 || w<1) return 0;
 PROFILE_GEOMETRY_PHASE(projection_ticks);
 int iz,iw;
 int sx=project_endpoint(&points[s->a],u,z,&iz);
 int tx=project_endpoint(&points[s->b],v,w,&iw);
 if(tx<=sx || tx<=0 || sx>=WIDTH*256) return 0;
 int lo=bounded((sx+RENDER_STEP*128-1)/(RENDER_STEP*256)*RENDER_STEP,0,WIDTH);
 int hi=bounded((tx+RENDER_STEP*128-1)/(RENDER_STEP*256)*RENDER_STEP,0,WIDTH);
 int x;
 for(x=lo;x<hi && view->top[x]>=view->bottom[x];x+=RENDER_STEP) {}
 if(x>=hi) return 0;
 /* Match the segment renderer's initial trailing-occlusion trim. lo itself
  * must not move: doing so changes inverse-depth center rounding. */
 while(hi>lo && view->top[hi-RENDER_STEP]>=view->bottom[hi-RENDER_STEP]) hi-=RENDER_STEP;
 if(iw==iz) { c->inv=iz*16; c->step=0; }
 else {
  int32_t step=inverse_depth_step(iw-iz,(unsigned)(tx-sx));
  c->inv=iz*16+trunc_shift_s32((int32_t)(lo*256+RENDER_STEP*128-sx)*step,8);
  c->step=hi-lo==RENDER_STEP?0:step*RENDER_STEP;
 }
 int eye40=view->eye*40;
 c->ceiling=s->ceiling40-eye40; c->floor=s->floor40-eye40;
 c->upper=s->upper40-eye40; c->lower=s->lower40-eye40;
 c->lo=(int16_t)lo; c->hi=(int16_t)hi; c->next_x=(int16_t)lo;
 c->flags=s->flags; c->shade=(uint16_t)(s->shade*(RENDER_STEP==2?0x1111:17));
 c->floor_color=(uint16_t)((RENDER_EYE_CULL && c->floor>=0?1:2)*(RENDER_STEP==2?0x1111:17));
 c->touched=0;
 return 1;
}
#ifndef __m68k__
static inline __attribute__((always_inline)) void
 span(uint8_t *column,int a,int b,unsigned color,unsigned *pixels) {
 if(a>=b) return;
 *pixels+=(unsigned)(b-a)*RENDER_STEP;
 for(;a<b;a++) for(unsigned j=0;j<RENDER_STEP;j++)
  column[tile_rows[a]+j]=(uint8_t)color;
}
#if DRAW_PLANES
#if PROFILE_STAGES >= 2
static inline void span_plane(uint8_t *column,int a,int b,unsigned color,unsigned *pixels) {
 if(a>=b) return;
 PROFILE_SPAN_BEGIN;
 span(column,a,b,color,pixels);
 PROFILE_SPAN_END(flat_ticks);
}
static inline void span_wall(uint8_t *column,int a,int b,unsigned color,unsigned *pixels) {
 if(a>=b) return;
 PROFILE_SPAN_BEGIN;
 span(column,a,b,color,pixels);
 PROFILE_SPAN_END(wall_ticks);
}
#else
#define span_plane span
#define span_wall span
#endif
#else
static inline void span_plane(uint8_t *column,int a,int b,unsigned color,unsigned *pixels) {
 (void)column; (void)a; (void)b; (void)color; (void)pixels;
}
#if PROFILE_STAGES >= 2
static inline void span_wall(uint8_t *column,int a,int b,unsigned color,unsigned *pixels) {
 if(a>=b) return;
 PROFILE_SPAN_BEGIN;
 span(column,a,b,color,pixels);
 PROFILE_SPAN_END(wall_ticks);
}
#else
#define span_wall span
#endif
#endif
static __attribute__((noinline)) void execute_columns(StairCommand *commands,unsigned count,
                     unsigned first_x,unsigned last_x,const StairBlockView *view,unsigned *open) {
#if PROFILE_STAGES == 1
 uint32_t start=profile_clock_now();
#endif
 unsigned pixels=0,columns=0,closed=0,i;
 for(unsigned x=first_x;x<last_x;x+=RENDER_STEP) {
  int top=view->top[x],bottom=view->bottom[x];
  if(top>=bottom) continue;
  uint8_t *column=tiles+tile_columns[x];
  for(i=0;i<count && top<bottom;i++) {
   StairCommand *c=&commands[i];
   if((int)x<c->lo || (int)x>=c->hi) continue;
   /* Normally next_x == x; catch up only across skipped closed columns. */
   if((int)x!=c->next_x)
    c->inv+=c->step*(((int)x-c->next_x)/RENDER_STEP);
   int iv=bounded(trunc_shift_s32(c->inv,4),1,65535);
   c->inv+=c->step; c->next_x=(int16_t)(x+RENDER_STEP);
   int yc=bounded(project_vertical_scaled(c->ceiling,(uint16_t)iv),top,bottom);
   int yf=bounded(project_vertical_scaled(c->floor,(uint16_t)iv),yc,bottom);
   span_plane(column,top,yc,0x3333,&pixels);
   span_plane(column,yf,bottom,c->floor_color,&pixels);
   if(c->flags&MAP_STAIR_SOLID) {
    span_wall(column,yc,yf,c->shade,&pixels);
    top=bottom=0;
   } else {
    int bc=c->flags&MAP_STAIR_UPPER?
      bounded(project_vertical_scaled(c->upper,(uint16_t)iv),yc,yf):yc;
    int bf=c->flags&MAP_STAIR_LOWER?
      bounded(project_vertical_scaled(c->lower,(uint16_t)iv),bc,yf):yf;
    if(c->flags&MAP_STAIR_UPPER) span_wall(column,yc,bc,c->shade,&pixels);
    if(c->flags&MAP_STAIR_LOWER) span_wall(column,bf,yf,c->shade,&pixels);
    top=bc; bottom=bf;
   }
   if(!c->touched) { c->touched=1; ++render_stats.segs; }
   ++columns;
#ifdef RENDER_TEST_REFERENCE
   if(c->flags&MAP_STAIR_STEP) ++render_test_stair_columns;
#endif
  }
  view->top[x]=(int16_t)top; view->bottom[x]=(int16_t)bottom;
  closed+=top>=bottom;
 }
 *open-=closed;
 render_stats.pixels+=pixels; render_stats.columns+=columns;
 stair_block_columns+=columns;
#ifdef RENDER_TEST_REFERENCE
 render_test_block_columns+=columns;
#endif
#if PROFILE_STAGES == 1
 raster_ticks+=profile_clock_now()-start;
#endif
}
#endif
int draw_stair_block(unsigned packet,unsigned side,int unclipped,const uint8_t *pvs,
                     const StairBlockView *view,unsigned *open) {
 const MapStairBlock *block=&map_stair_blocks[packet];
 const MapStairPacket *p=&map_stair_packets[packet];
 if(!block->vertices || block->vertices>MAP_STAIR_VERTEX_LIMIT ||
    block->count[side]>MAP_STAIR_BLOCK_LIMIT || p->count>32) return 0;
 /* Bounded automatic workspace; no persistent buffer and no nested blocks. */
 StairPoint points[MAP_STAIR_VERTEX_LIMIT];
 StairCommand commands[MAP_STAIR_BLOCK_LIMIT];
 uint8_t allowed[32];
 unsigned count=0,first_x=WIDTH,last_x=0,i,leaf_index=0;
 for(i=0;i<block->vertices;i++) {
  int u,z;
  rotate_vertex(view,map_stair_vertices[block->first_vertex+i],&u,&z);
  /* Map/compiler bounds keep Q4 camera coordinates in signed words. */
  if(u<INT16_MIN || u>INT16_MAX || z<INT16_MIN || z>INT16_MAX) return 0;
  points[i].u=(int16_t)u; points[i].z=(int16_t)z; points[i].ready=0;
 }
 for(i=0;i<p->count;i++) {
  unsigned leaf=map_stair_leaves[p->first[side]+i].leaf;
  unsigned sector=map_leaves[leaf].sector;
  allowed[i]=0;
  if(!bounds_in_range(&map_leaf_bounds[leaf],view->camera_x,view->camera_y))
   ++render_stats.distance_culled;
  else if(pvs && !(pvs[sector/8]&(1u<<(sector&7)))) ++render_stats.culled;
  else { allowed[i]=1; ++render_stats.leaves; }
 }
 for(i=0;i<block->count[side];i++) {
  PROFILE_GEOMETRY_PHASE(transform_ticks);
  const MapStairSurface *s=&map_stair_surfaces[block->first[side]+i];
  while(leaf_index<p->count && map_stair_leaves[p->first[side]+leaf_index].leaf!=s->leaf)
   ++leaf_index;
  if(leaf_index==p->count || !allowed[leaf_index]) continue;
  StairCommand *c=&commands[count];
  if(!prepare(c,s,view,points,unclipped)) continue;
  if((unsigned)c->lo<first_x) first_x=(unsigned)c->lo;
  if((unsigned)c->hi>last_x) last_x=(unsigned)c->hi;
  ++count;
 }
 PROFILE_GEOMETRY_PHASE(column_ticks);
 ++stair_block_calls;
 stair_block_surfaces+=count;
#ifdef RENDER_TEST_REFERENCE
 ++render_test_block_calls;
#endif
#ifdef __m68k__
 if(count) {
  StairBlockRaster raster;
  raster.commands=commands;
  raster.top=view->top+first_x; raster.bottom=view->bottom+first_x;
  raster.column=tiles+tile_columns[first_x];
  raster.first_x=(uint16_t)first_x; raster.last_x=(uint16_t)last_x;
  raster.count=(uint16_t)count;
  raster.pixels=raster.columns=raster.closed=raster.segments=raster.step_columns=0;
#if PROFILE_STAGES == 1
  uint32_t start=profile_clock_now();
#endif
  stair_block_raster(&raster);
#if PROFILE_STAGES == 1
  raster_ticks+=profile_clock_now()-start;
#endif
  render_stats.pixels+=(unsigned)raster.pixels*RENDER_STEP;
  render_stats.columns+=raster.columns; render_stats.segs+=raster.segments;
  *open-=raster.closed;
  stair_block_columns+=raster.columns;
#ifdef RENDER_TEST_REFERENCE
  render_test_stair_columns+=raster.step_columns;
  render_test_block_columns+=raster.columns;
#endif
 }
#else
 execute_columns(commands,count,first_x,last_x,view,open);
#endif
 return 1;
}
#endif
