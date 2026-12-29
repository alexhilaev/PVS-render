#include "portal.h"
#include "fixed_math.h"
#include "projection.h"
#include "interpolation.h"
#include "edge_tracer.h"
#include "stair_kernel.h"
#include "stair_block.h"
#include "render_profile.h"
#ifndef STAIR_EDGES
#define STAIR_EDGES 1
#endif
#include "visibility.h"
#ifndef INLINE_FLAT
#define INLINE_FLAT 1
#endif
#include "tile_flat_inline.h"
#ifndef STAIR_PACKETS
#define STAIR_PACKETS 1
#endif
#ifndef PRECOMPILED_STAIRS
#define PRECOMPILED_STAIRS 1
#endif
#ifdef RENDER_TEST_REFERENCE
static int force_general;
int render_test_disable_lod;
unsigned long render_test_lod_checks,render_test_lod_leaves;
#define USE_LOD (PRECOMPILED_LOD && !force_general && !render_test_disable_lod)
unsigned long render_test_stair_columns,render_test_packets,render_test_unclipped;
unsigned long render_test_edge_columns;
unsigned long render_test_wall_edge_columns,render_test_solid_edge_columns,render_test_portal_edge_columns;
#define USE_COMPILED_VIS (COMPILED_VIS && !force_general)
#define USE_WALL_EDGES (WALL_EDGES && !force_general)
#define USE_STAIR_BLOCK (STAIR_BLOCK && !force_general)
#define USE_SOLID_KERNEL (SOLID_KERNEL && !force_general)
#define USE_STAIR_PACKETS (STAIR_PACKETS && !force_general)
#define USE_COMPILED_STAIRS (PRECOMPILED_STAIRS && !force_general)
#else
#define USE_LOD PRECOMPILED_LOD
#define USE_COMPILED_VIS COMPILED_VIS
#define USE_WALL_EDGES WALL_EDGES
#define USE_STAIR_BLOCK STAIR_BLOCK
#define USE_SOLID_KERNEL SOLID_KERNEL
#define USE_STAIR_PACKETS STAIR_PACKETS
#define USE_COMPILED_STAIRS PRECOMPILED_STAIRS
#endif
#ifndef USE_PVS
#define USE_PVS 1
#endif
#ifndef BOUNDS_RECIPROCAL
#define BOUNDS_RECIPROCAL 0
#endif
extern const uint16_t depth_inverse[16385],tile_rows[112],tile_columns[80];
#ifdef __m68k__
extern void tile_flat(uint8_t *,int,int,uint32_t);
extern void tile_flat_pair(uint8_t *,int,int,uint32_t);
#endif
uint8_t tiles[TILE_BYTES] __attribute__((aligned(4)));
RenderStats render_stats;
static int16_t clip_top[WIDTH],clip_bottom[WIDTH];
static int camera_x,camera_y,eye,cs,sn;
static int32_t camera_z,camera_u;
static const MapRotation *rotations;
static unsigned swap_axes,negate_z,negate_u;
static inline void rotate_point(unsigned id,int *u,int *z) {
 const MapRotation *r=&rotations[id];
 int32_t rz=swap_axes?r->u:r->z,ru=swap_axes?r->z:r->u;
 if(negate_z) rz=-rz;
 if(negate_u) ru=-ru;
 *z=trunc_shift_s32(rz-camera_z,10); *u=trunc_shift_s32(ru-camera_u,10);
}
static unsigned open_columns;
#if PROFILE_STAGES
volatile uint32_t raster_ticks,geometry_ticks;
#endif
#if PROFILE_STAGES >= 2
volatile uint32_t surface_ticks,traversal_ticks,flat_ticks,wall_ticks;
#endif
#if PROFILE_STAGES == 3
volatile uint32_t transform_ticks,clipping_ticks,projection_ticks,column_ticks;
volatile uint32_t *profile_geometry_counter;
uint32_t profile_geometry_start;
#endif
static unsigned offset(unsigned x,unsigned y) {
 return tile_rows[y]+tile_columns[x];
}
uint8_t pixel_at(unsigned x,unsigned y) { return tiles[offset(x,y)]&15; }
static inline __attribute__((always_inline)) void flat(int x,int a,int b,unsigned color) {
 if(a>=b) return;
 render_stats.pixels+=(unsigned)(b-a)*RENDER_STEP;
#ifdef __m68k__
#if INLINE_FLAT
 tile_flat_inline(tiles+offset(x,a),b-a,a&7,color*(RENDER_STEP==2?0x1111:17));
#elif RENDER_STEP == 2
 tile_flat_pair(tiles+offset(x,a),b-a,a&7,color*0x1111);
#else
 tile_flat(tiles+offset(x,a),b-a,a&7,color*17);
#endif
#else
 while(a<b) {
  unsigned j;
  for(j=0;j<RENDER_STEP;j++) tiles[offset(x+j,a)]=(uint8_t)(color*17);
  ++a;
 }
#endif
}
/* Keep the uninstrumented flat writer unchanged in normal builds. */
#if !DRAW_PLANES
static inline __attribute__((always_inline)) void flat_plane(int x,int a,int b,unsigned color) {
 (void)x; (void)a; (void)b; (void)color;
}
static inline __attribute__((always_inline)) void flat_wall(int x,int a,int b,unsigned color) {
 flat(x,a,b,color);
}
#elif PROFILE_STAGES >= 2
static inline __attribute__((always_inline)) void flat_plane(int x,int a,int b,unsigned color) {
 if(a>=b) return;
 PROFILE_SPAN_BEGIN;
 flat(x,a,b,color);
 PROFILE_SPAN_END(flat_ticks);
}
static inline __attribute__((always_inline)) void flat_wall(int x,int a,int b,unsigned color) {
 if(a>=b) return;
 PROFILE_SPAN_BEGIN;
 flat(x,a,b,color);
 PROFILE_SPAN_END(wall_ticks);
}
#else
#define flat_plane flat
#define flat_wall flat
#endif
#if !DRAW_PLANES
static inline void draw_split_background(void) {
 unsigned x;
 for(x=0;x<WIDTH;x+=RENDER_STEP) {
  flat(x,0,HEIGHT/2,3);
  flat(x,HEIGHT/2,HEIGHT,2);
 }
}
#else
#define draw_split_background() ((void)0)
#endif
static int clamp(int a,int lo,int hi) { return a<lo?lo:a>hi?hi:a; }
static int screen_y(int scaled,int inverse) {
 return project_vertical_scaled(scaled,(uint16_t)inverse);
}
/* Clip in Q4 camera space before division. The fractional near plane is
 * 1/16 world unit, not four units: nearby side walls must not disappear. */
static int clip_plane(int *u,int *z,int *v,int *w,int a,int b) {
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
/* Exact offline vertex rotations; only the camera translation is dynamic. */
#if PROFILE_STAGES >= 2
#define draw_seg draw_seg_work
#endif
static __attribute__((noinline)) void draw_seg(unsigned encoded) {
 unsigned id=encoded&0x7fff;
 const MapSeg *s=&map_segs[id];
 const MapSegRender *recipe=&map_seg_render[id];
 const MapSector *sectors=map_sectors;
#if PRECOMPILED_LOD
 if(encoded&0x20000u) { recipe=&map_lod_render[id]; sectors=map_lod_sectors; }
#endif
 const MapVertex *a=&map_vertices[s->a],*b=&map_vertices[s->b];
 int u,v,z,w,sx,tx,iz,iw,lo,hi,x,solid;
 int fc,ff,bc_scaled=0,bf_scaled=0;
 int upper_wall=0,lower_wall=0;
 unsigned shade,floor_color;
 int32_t inv,step;
 const MapSector *front=&sectors[s->front],*back=0;
 /* Uniform flat planes need no separator between identical height volumes.
  * Blocking lines still collide, but an untextured two-sided middle is absent. */
 if(USE_COMPILED_STAIRS) {
  if(recipe->kind==MAP_RENDER_SKIP) return;
 } else if(s->back>=0 && front->floor==sectors[s->back].floor &&
           front->ceiling==sectors[s->back].ceiling) return;
 rotate_point(s->a,&u,&z); rotate_point(s->b,&v,&w);
 /* Reject wholly behind-camera segments before the two facing multiplies.
  * Retain the world-space test for survivors: quantized rotations are not
  * an exact replacement for segment orientation. */
 if(z<1 && w<1) return;
 if(!(encoded&0x8000) &&
    mul_s16(b->x-a->x,camera_y-a->y)-mul_s16(b->y-a->y,camera_x-a->x)>=0) return;
 PROFILE_GEOMETRY_PHASE(clipping_ticks);
 if(!(encoded&0x10000)) {
  if(!clip_plane(&u,&z,&v,&w,z-1,w-1)) return;
  if(!clip_plane(&u,&z,&v,&w,z+u,w+v)) return;
  if(!clip_plane(&u,&z,&v,&w,z-u,w-v)) return;
 }
 if(z<1 || w<1) return;
 PROFILE_GEOMETRY_PHASE(projection_ticks);
 /* Frustum-clipped screen coordinates Q8. */
 sx=clamp(40*256-div_s32_positive((int32_t)u*(40*256),(unsigned)z),0,WIDTH*256);
 tx=clamp(40*256-div_s32_positive((int32_t)v*(40*256),(unsigned)w),0,WIDTH*256);
 if(tx<=sx || tx<=0 || sx>=WIDTH*256) return;
 /* Pixel center coverage, shared boundaries have the same ownership rule. */
 lo=clamp((sx+RENDER_STEP*128-1)/(RENDER_STEP*256)*RENDER_STEP,0,WIDTH);
 hi=clamp((tx+RENDER_STEP*128-1)/(RENDER_STEP*256)*RENDER_STEP,0,WIDTH);
 for(x=lo;x<hi && clip_top[x]>=clip_bottom[x];x+=RENDER_STEP) {}
 if(x>=hi) return;
 while(hi>lo && clip_top[hi-RENDER_STEP]>=clip_bottom[hi-RENDER_STEP]) hi-=RENDER_STEP;
 iz=z<=16384?depth_inverse[z]:(int)div_u32(1048576,(unsigned)z);
 iw=w<=16384?depth_inverse[w]:(int)div_u32(1048576,(unsigned)w);
 if(iw==iz) {
  inv=iz*16; step=0;
 } else {
  step=inverse_depth_step(iw-iz,(unsigned)(tx-sx));
  inv=iz*16+trunc_shift_s32((int32_t)(lo*256+RENDER_STEP*128-sx)*step,8);
  /* A single sample still needs exact center interpolation, but no
   * subsequent depth advancement. */
  step=hi-lo==RENDER_STEP?0:step*RENDER_STEP;
 }
 if(USE_COMPILED_STAIRS && recipe->kind==MAP_RENDER_FLOOR_STEP) {
  /* Compiler proved: open portal, equal ceilings, higher back floor.
   * Preserve the general path's projection/clamp and span ownership exactly. */
  int eye40=eye*40;
  fc=recipe->ceiling40-eye40;
  ff=recipe->floor40-eye40;
  bf_scaled=recipe->back_floor40-eye40;
  floor_color=RENDER_EYE_CULL && ff>=0?1:2;
  shade=recipe->shade;
  ++render_stats.segs;
#if PROFILE_STAGES == 1
  uint32_t stair_start=profile_clock_now();
#endif
  PROFILE_GEOMETRY_PHASE(column_ticks);
  /* Wider unsaturated spans amortize tracer setup. Saturated near-plane
   * spans and tiny fragments retain the multiply-based reference loop. */
  int count=(hi-lo)/RENDER_STEP;
  int32_t last=inv+step*(count-1);
  if(STAIR_EDGES && count>=4 && inv>=16 && inv<=1048575 &&
     last>=16 && last<=1048575) {
   int q=step>>4;
   unsigned remainder=(unsigned)step&15, fraction=(unsigned)inv&15;
#if defined(__m68k__) && STAIR_KERNEL
   /* Explicit stores avoid freestanding GCC aggregate memcpy/memset calls. */
   StairKernel kernel;
   kernel.ceiling=edge_tracer_init(fc,(unsigned)inv>>4,q);
   kernel.floor=edge_tracer_init(ff,(unsigned)inv>>4,q);
   kernel.riser=edge_tracer_init(bf_scaled,(unsigned)inv>>4,q);
   kernel.top=clip_top+lo; kernel.bottom=clip_bottom+lo;
   kernel.column=tiles+tile_columns[lo];
   kernel.count=(uint16_t)count; kernel.fraction=(uint16_t)fraction;
   kernel.remainder=(uint16_t)remainder;
   kernel.floor_color=(uint16_t)(floor_color*(RENDER_STEP==2?0x1111:17));
   kernel.shade=(uint16_t)(shade*(RENDER_STEP==2?0x1111:17));
   kernel.pixels=kernel.columns=kernel.closed=0;
   stair_kernel(&kernel);
   render_stats.pixels+=(unsigned)kernel.pixels*RENDER_STEP;
   render_stats.columns+=kernel.columns;
   open_columns-=kernel.closed;
#ifdef RENDER_TEST_REFERENCE
   render_test_stair_columns+=kernel.columns;
   render_test_edge_columns+=kernel.columns;
#endif
#else
   EdgeTracer ceiling=edge_tracer_init(fc,(unsigned)inv>>4,q);
   EdgeTracer floor=edge_tracer_init(ff,(unsigned)inv>>4,q);
   EdgeTracer riser=edge_tracer_init(bf_scaled,(unsigned)inv>>4,q);
   for(x=lo;x<hi;x+=RENDER_STEP) {
    int top=clip_top[x],bottom=clip_bottom[x];
    unsigned carry;
    if(top<bottom) {
     int yc=clamp(edge_tracer_y(&ceiling),top,bottom);
     int yf=clamp(edge_tracer_y(&floor),yc,bottom);
     int bf=clamp(edge_tracer_y(&riser),yc,yf);
     flat_plane(x,top,yc,3);
     flat_plane(x,yf,bottom,floor_color);
     flat_wall(x,bf,yf,shade);
     clip_top[x]=(int16_t)yc;
     clip_bottom[x]=(int16_t)bf;
     if(yc>=bf) --open_columns;
     ++render_stats.columns;
#ifdef RENDER_TEST_REFERENCE
     ++render_test_stair_columns;
     ++render_test_edge_columns;
#endif
    }
    fraction+=remainder;
    carry=fraction>>4;
    fraction&=15;
    edge_tracer_advance(&ceiling,carry);
    edge_tracer_advance(&floor,carry);
    edge_tracer_advance(&riser,carry);
   }
#endif
  } else for(x=lo;x<hi;x+=RENDER_STEP,inv+=step) {
   int top=clip_top[x],bottom=clip_bottom[x],iv,yc,yf,bf;
   if(top>=bottom) continue;
   iv=clamp(trunc_shift_s32(inv,4),1,65535);
   yc=clamp(screen_y(fc,iv),top,bottom);
   yf=clamp(screen_y(ff,iv),yc,bottom);
   bf=clamp(screen_y(bf_scaled,iv),yc,yf);
   flat_plane(x,top,yc,3);
   flat_plane(x,yf,bottom,floor_color);
   flat_wall(x,bf,yf,shade);
#ifdef RENDER_TEST_REFERENCE
   ++render_test_stair_columns;
#endif
   clip_top[x]=(int16_t)yc;
   clip_bottom[x]=(int16_t)bf;
   if(yc>=bf) --open_columns;
   ++render_stats.columns;
  }
#if PROFILE_STAGES == 1
  raster_ticks+=profile_clock_now()-stair_start;
#endif
  return;
 }
 solid=s->back<0;
 if(!solid) {
  back=&sectors[s->back];
  solid=back->floor>=front->ceiling || back->ceiling<=front->floor || back->floor>=back->ceiling;
  upper_wall=back->ceiling<front->ceiling;
  lower_wall=back->floor>front->floor;
#if PRECOMPILED_LOD
  if(encoded&0x20000u) {
   if(map_lod_flags[id]&1) upper_wall=0;
   if(map_lod_flags[id]&2) lower_wall=0;
  }
#endif
  if(upper_wall) bc_scaled=(back->ceiling-eye)*40;
  if(lower_wall) bf_scaled=(back->floor-eye)*40;
 }
 fc=(front->ceiling-eye)*40; ff=(front->floor-eye)*40;
 floor_color=RENDER_EYE_CULL && front->floor>=eye?1:2;
 shade=front->light<96?4:front->light<160?5:front->light<224?13:14;
 ++render_stats.segs;
#if PROFILE_STAGES == 1
 uint32_t raster_start=profile_clock_now();
#endif
 PROFILE_GEOMETRY_PHASE(column_ticks);
#if defined(__m68k__) && SOLID_KERNEL
 /* Solid walls are a second compiler-independent recipe: same two planes,
  * one opaque middle, and a closed aperture. Keep the general loop oracle. */
 if(USE_SOLID_KERNEL && solid && hi-lo>=4*RENDER_STEP && inv>=16 && inv<=1048575) {
  int count=(hi-lo)/RENDER_STEP;
  int32_t last=inv+step*(count-1);
  if(last>=16 && last<=1048575) {
   int q=step>>4;
   StairKernel kernel;
   kernel.ceiling=edge_tracer_init(fc,(unsigned)inv>>4,q);
   kernel.floor=edge_tracer_init(ff,(unsigned)inv>>4,q);
   kernel.top=clip_top+lo; kernel.bottom=clip_bottom+lo;
   kernel.column=tiles+tile_columns[lo];
   kernel.count=(uint16_t)count; kernel.fraction=(uint16_t)((unsigned)inv&15);
   kernel.remainder=(uint16_t)((unsigned)step&15);
   kernel.floor_color=(uint16_t)(floor_color*(RENDER_STEP==2?0x1111:17));
   kernel.shade=(uint16_t)(shade*(RENDER_STEP==2?0x1111:17));
   kernel.pixels=kernel.columns=kernel.closed=0;
   solid_kernel(&kernel);
   render_stats.pixels+=(unsigned)kernel.pixels*RENDER_STEP;
   render_stats.columns+=kernel.columns;
   open_columns-=kernel.closed;
   goto general_raster_done;
  }
 }
#endif
#if WALL_EDGES
 /* Interpolate exact unrounded height products, not rounded endpoint Ys.
  * Saturated inverse depths and tiny spans retain the independent loop. */
 if(USE_WALL_EDGES && hi-lo>=4*RENDER_STEP && inv>=16 && inv<=1048575) {
  int count=(hi-lo)/RENDER_STEP;
  int32_t last=inv+step*(count-1);
  int q=step>>4;
  if(last>=16 && last<=1048575 && q>=INT16_MIN && q<=INT16_MAX) {
   unsigned remainder=(unsigned)step&15,fraction=(unsigned)inv&15;
   EdgeTracer ceiling=edge_tracer_init(fc,(unsigned)inv>>4,q);
   EdgeTracer floor=edge_tracer_init(ff,(unsigned)inv>>4,q);
   EdgeTracer upper={0},lower={0};
   if(!solid && upper_wall) upper=edge_tracer_init(bc_scaled,(unsigned)inv>>4,q);
   if(!solid && lower_wall) lower=edge_tracer_init(bf_scaled,(unsigned)inv>>4,q);
   for(x=lo;x<hi;x+=RENDER_STEP) {
    int top=clip_top[x],bottom=clip_bottom[x];
    unsigned carry;
    if(top<bottom) {
     int yc=clamp(edge_tracer_y(&ceiling),top,bottom);
     int yf=clamp(edge_tracer_y(&floor),yc,bottom);
     flat_plane(x,top,yc,3);
     flat_plane(x,yf,bottom,floor_color);
     if(solid) {
      flat_wall(x,yc,yf,shade);
      clip_top[x]=clip_bottom[x]=0; --open_columns;
     } else {
      int bc=upper_wall?clamp(edge_tracer_y(&upper),yc,yf):yc;
      int bf=lower_wall?clamp(edge_tracer_y(&lower),bc,yf):yf;
      if(upper_wall) flat_wall(x,yc,bc,shade);
      if(lower_wall) flat_wall(x,bf,yf,shade);
      clip_top[x]=(int16_t)bc; clip_bottom[x]=(int16_t)bf;
      if(bc>=bf) --open_columns;
     }
     ++render_stats.columns;
#ifdef RENDER_TEST_REFERENCE
     ++render_test_wall_edge_columns;
     if(solid) ++render_test_solid_edge_columns;
     else ++render_test_portal_edge_columns;
#endif
    }
    /* Closed columns must still advance all products and the fraction. */
    fraction+=remainder;
    carry=fraction>>4; fraction&=15;
    edge_tracer_advance(&ceiling,carry);
    edge_tracer_advance(&floor,carry);
    if(!solid && upper_wall) edge_tracer_advance(&upper,carry);
    if(!solid && lower_wall) edge_tracer_advance(&lower,carry);
   }
   goto general_raster_done;
  }
 }
#endif
 for(x=lo;x<hi;x+=RENDER_STEP,inv+=step) {
  int top=clip_top[x],bottom=clip_bottom[x],yc,yf,iv;
  if(top>=bottom) continue;
  iv=clamp(trunc_shift_s32(inv,4),1,65535);
  yc=clamp(screen_y(fc,iv),top,bottom);
  yf=clamp(screen_y(ff,iv),yc,bottom);
  flat_plane(x,top,yc,3);
  /* An at/above-eye floor has no visible top face. Its projected edge is
   * still needed for walls/apertures; use void rather than invent a floor
   * surface in any uncovered region. Never discard the riser/sector. */
  flat_plane(x,yf,bottom,floor_color);
  if(solid) {
   flat_wall(x,yc,yf,shade);
   clip_top[x]=clip_bottom[x]=0; --open_columns;
  } else {
   /* Projection is monotone in height. An equal/higher back ceiling
    * clamps to yc; an equal/lower back floor clamps to yf. Stair portals
    * commonly need only one of these two extra projections. */
   int bc=upper_wall?clamp(screen_y(bc_scaled,iv),yc,yf):yc;
   int bf=lower_wall?clamp(screen_y(bf_scaled,iv),bc,yf):yf;
   if(upper_wall) flat_wall(x,yc,bc,shade);
   if(lower_wall) flat_wall(x,bf,yf,shade);
   clip_top[x]=(int16_t)bc; clip_bottom[x]=(int16_t)bf;
   if(bc>=bf) --open_columns;
  }
  ++render_stats.columns;
 }
#if WALL_EDGES || (defined(__m68k__) && SOLID_KERNEL)
 general_raster_done: ;
#endif
#if PROFILE_STAGES == 1
 raster_ticks+=profile_clock_now()-raster_start;
#endif
}
#if PROFILE_STAGES >= 2
#undef draw_seg
static __attribute__((noinline)) void draw_seg(unsigned encoded) {
 uint32_t start=profile_clock_now();
 PROFILE_GEOMETRY_BEGIN(transform_ticks);
 draw_seg_work(encoded);
 PROFILE_GEOMETRY_END();
 surface_ticks+=profile_clock_now()-start;
}
#endif
/* Project the two silhouette corners of a conservative world-space AABB.
 * Any near-plane ambiguity keeps the subtree. Two sample columns of padding
 * cover endpoint rounding; only an entirely closed interval may be discarded. */
static int bounds_visible(uint16_t ref) {
 const MapBounds *b=ref&0x8000?&map_leaf_bounds[ref&0x7fff]:&map_node_bounds[ref];
 int x1,x2,y1,y2,u,v,z,w,lo,hi,x;
 if(camera_x<b->minx) {
  if(camera_y<b->miny) { x1=b->maxx;y1=b->miny;x2=b->minx;y2=b->maxy; }
  else if(camera_y>b->maxy) { x1=b->minx;y1=b->miny;x2=b->maxx;y2=b->maxy; }
  else { x1=x2=b->minx;y1=b->miny;y2=b->maxy; }
 } else if(camera_x>b->maxx) {
  if(camera_y<b->miny) { x1=b->minx;y1=b->miny;x2=b->maxx;y2=b->maxy; }
  else if(camera_y>b->maxy) { x1=b->maxx;y1=b->miny;x2=b->minx;y2=b->maxy; }
  else { x1=x2=b->maxx;y1=b->miny;y2=b->maxy; }
 } else {
  if(camera_y>=b->miny && camera_y<=b->maxy) return 1;
  x1=b->minx;x2=b->maxx;
  y1=y2=camera_y<b->miny?b->miny:b->maxy;
 }
 rotate_point(b->corners[(x1==b->maxx?2:0)+(y1==b->maxy)],&u,&z);
 rotate_point(b->corners[(x2==b->maxx?2:0)+(y2==b->maxy)],&v,&w);
 if(z<1 || w<1) {
  /* A cheap support-point test rejects boxes wholly behind the near plane. */
  int bx=(cs>=0?b->maxx:b->minx)-camera_x;
  int by=(sn>=0?b->maxy:b->miny)-camera_y;
  return mul_s16(bx,cs)+mul_s16(by,sn)>=1024;
 }
#if BOUNDS_RECIPROCAL
 /* Keep ambiguous/out-of-table bounds rather than risk a false rejection.
  * The original behind-camera support test above still runs first. */
 if(z<16 || w<16 || z>16384 || w>16384) return 1;
 if(u < -6553 || u > 6553 || v < -6553 || v > 6553) return 1;
 lo=40-(height_product((int16_t)(u*5),depth_inverse[z])>>1);
 hi=40-(height_product((int16_t)(v*5),depth_inverse[w])>>1);
#else
 lo=40-div_s32_positive((int32_t)u*40,(unsigned)z);hi=40-div_s32_positive((int32_t)v*40,(unsigned)w);
#endif
 if(lo>hi) { x=lo;lo=hi;hi=x; }
 lo=clamp(lo-2,0,WIDTH);hi=clamp(hi+3,0,WIDTH);
 lo=lo/RENDER_STEP*RENDER_STEP;
 for(x=lo;x<hi;x+=RENDER_STEP) if(clip_top[x]<clip_bottom[x]) return 1;
 return 0;
}
/* Bounds corners enclose all endpoints. A four-Q4-unit margin covers
 * independent truncation of the two rotated coordinates in z +/- u. */
static int packet_inside_frustum(const MapBounds *b) {
 unsigned i;
 for(i=0;i<4;i++) {
  int u,z;
  rotate_point(b->corners[i],&u,&z);
  if(z<4 || z+u<4 || z-u<4) return 0;
 }
 return 1;
}
#if STAIR_BLOCK
/* Keep block-only automatic state out of the legacy packet renderer's frame. */
static __attribute__((noinline)) int try_stair_block(unsigned packet,unsigned side,
                                                  unsigned unclipped,const uint8_t *pvs) {
 StairBlockView view;
 view.rotations=rotations;
 view.camera_z=camera_z; view.camera_u=camera_u;
 view.camera_x=camera_x; view.camera_y=camera_y; view.eye=eye;
 view.swap_axes=swap_axes; view.negate_z=negate_z; view.negate_u=negate_u;
 view.top=clip_top; view.bottom=clip_bottom;
#if PROFILE_STAGES >= 2
 uint32_t start=profile_clock_now();
 PROFILE_GEOMETRY_BEGIN(transform_ticks);
 int result=draw_stair_block(packet,side,unclipped!=0,pvs,&view,&open_columns);
 PROFILE_GEOMETRY_END();
 surface_ticks+=profile_clock_now()-start;
 return result;
#else
 return draw_stair_block(packet,side,unclipped!=0,pvs,&view,&open_columns);
#endif
}
#endif
static int draw_stair_packet(unsigned ref,const uint8_t *pvs) {
 const MapStairPacket *p=&map_stair_packets[map_node_packet[ref]-1];
 int coordinate=p->axis?camera_y:camera_x;
 unsigned side,i,unclipped;
 if(coordinate<p->low) side=0;
 else if(coordinate>p->high) side=1;
 else return 0; /* Interior/side view: use the original BSP. */
 unclipped=packet_inside_frustum(&map_node_bounds[ref])?0x10000:0;
#ifdef RENDER_TEST_REFERENCE
 ++render_test_packets;
 render_test_unclipped+=unclipped!=0;
#endif
#if STAIR_BLOCK
 if(USE_STAIR_BLOCK && try_stair_block(map_node_packet[ref]-1,side,unclipped,pvs))
  return 1;
#endif
 for(i=0;i<p->count && open_columns;i++) {
  const MapStairLeaf *entry=&map_stair_leaves[p->first[side]+i];
  const MapLeaf *l=&map_leaves[entry->leaf];
  unsigned j;
  /* Keep leaf distance and PVS semantics even though internal BSP bounds
   * and side tests are bypassed. Other subtrees keep normal traversal. */
  if(!bounds_in_range(&map_leaf_bounds[entry->leaf],camera_x,camera_y)) {
   ++render_stats.distance_culled;
   continue;
  }
  if(pvs && !(pvs[l->sector/8]&(1u<<(l->sector&7)))) {
   ++render_stats.culled;
   continue;
  }
  ++render_stats.leaves;
  for(j=0;j<entry->count && open_columns;j++)
   draw_seg(map_stair_segs[entry->first+j]|unclipped);
 }
 return 1;
}
#if COMPILED_VIS
#ifdef RENDER_TEST_REFERENCE
unsigned long render_test_list_frames,render_test_list_leaves;
#endif
#if PRECOMPILED_LOD
/* Compiler caps groups at 255. Reset byte cache once per frame; each
 * reached group gets at most one squared-distance test, not one per segment. */
static uint8_t lod_state[256];
static unsigned lod_far(unsigned group) {
 unsigned state=lod_state[group];
 if(!state) {
  const MapLodBounds *b=&map_lod_bounds[group-1];
  int dx=camera_x<b->minx?b->minx-camera_x:camera_x>b->maxx?camera_x-b->maxx:0;
  int dy=camera_y<b->miny?b->miny-camera_y:camera_y>b->maxy?camera_y-b->maxy:0;
  /* Clamp axes first so signed word multiply inputs and sum cannot overflow. */
  state=(dx>PRECOMPILED_LOD || dy>PRECOMPILED_LOD ||
         mul_s16(dx,dx)+mul_s16(dy,dy)>PRECOMPILED_LOD*PRECOMPILED_LOD)?2:1;
  lod_state[group]=(uint8_t)state;
#ifdef RENDER_TEST_REFERENCE
  ++render_test_lod_checks;
#endif
 }
 return state==2;
}
#endif
static void draw_render_list(const uint8_t *pvs) {
 uint32_t ref=map_render_root;
 unsigned i;
 const MapRenderRange *region;
 /* Camera-region point location only. Never visit far children or geometry. */
 while(!(ref&0x80000000u)) {
  const MapRenderLocate *loc=&map_render_locator[ref];
  const MapNode *n=&map_nodes[loc->node];
  unsigned side=mul_s16(n->dx,camera_y-n->y)-mul_s16(n->dy,camera_x-n->x)>0;
  ref=loc->child[side];
 }
 ref&=0x7fffffffu;
 region=&map_render_regions[ref];
#ifdef RENDER_TEST_REFERENCE
 ++render_test_list_frames;
#endif
#if PRECOMPILED_LOD
 for(i=0;i<=map_lod_group_count;i++) lod_state[i]=0;
#endif
 for(i=0;i<region->count && open_columns;i++) {
  const MapRenderRange *chunk=&map_render_chunks[map_render_region_chunks[region->first+i]];
  unsigned j;
  for(j=0;j<chunk->count && open_columns;j++) {
   unsigned leaf=map_render_chunk_leaves[chunk->first+j],k;
   const MapLeaf *l=&map_leaves[leaf];
   if(!bounds_in_range(&map_leaf_bounds[leaf],camera_x,camera_y)) {
    ++render_stats.distance_culled;
    continue;
   }
   if(pvs && !(pvs[l->sector/8]&(1u<<(l->sector&7)))) {
    ++render_stats.culled;
    continue;
   }
   ++render_stats.leaves;
#ifdef RENDER_TEST_REFERENCE
   ++render_test_list_leaves;
#endif
#if PRECOMPILED_LOD
   if(USE_LOD && map_lod_leaf_group[leaf] && lod_far(map_lod_leaf_group[leaf])) {
    const MapRenderRange *far=&map_lod_ranges[leaf];
#ifdef RENDER_TEST_REFERENCE
    ++render_test_lod_leaves;
#endif
    for(k=0;k<far->count && open_columns;k++) draw_seg(map_lod_segs[far->first+k]|0x20000u);
   } else
#endif
   for(k=0;k<l->count && open_columns;k++) draw_seg(l->first+k);
  }
 }
}
#endif
void render_options(const Player *p,int use_pvs,int use_bounds) {
 uint16_t stack[64],ref=map_info.root; unsigned sp=0,x;
 int check_bounds=0;
 const uint8_t *pvs=0;
 render_stats=(RenderStats){0};
 draw_split_background();
 stair_block_calls=stair_block_columns=stair_block_surfaces=0;
#if RENDER_DISTANCE
 /* Distance leaves intentional apertures. The old unresolved-column PVS
  * fallback would otherwise redraw these frames. Use the unfiltered sector
  * set in capped mode; distance and BSP occlusion still prune subtrees. */
 use_pvs=0;
#endif
 camera_x=p->x/256; camera_y=p->y/256;
 cs=cos_table[p->angle&1023]; sn=sin_table[p->angle&1023];
 camera_z=mul_s16(camera_x,cs)+mul_s16(camera_y,sn);
 camera_u=mul_s16(camera_y,cs)-mul_s16(camera_x,sn);
 rotations=map_rotations+(unsigned)(p->angle&255)*map_rotation_stride;
 swap_axes=(p->angle>>8)&1;
 negate_z=((p->angle>>8)&3)>=2;
 negate_u=(((p->angle>>8)+1)&3)>=2;
 eye=map_sectors[p->sector].floor+EYE_HEIGHT;
 open_columns=WIDTH/RENDER_STEP;
 for(x=0;x<WIDTH;x++) { clip_top[x]=0; clip_bottom[x]=HEIGHT; }
 if(use_pvs) pvs=map_pvs+(unsigned)p->sector*map_info.pvs_stride;
#if COMPILED_VIS
 /* World movement enforces this compiler-proved camera domain. Keep the
  * reference path available for diagnostic callers outside it. */
 if(USE_COMPILED_VIS && camera_x>=-8192 && camera_x<=8192 &&
    camera_y>=-8192 && camera_y<=8192) draw_render_list(pvs);
 else
#endif
 for(;;) {
  const MapBounds *range_bounds=ref&0x8000?&map_leaf_bounds[ref&0x7fff]:&map_node_bounds[ref];
  if((use_bounds || (ref&0x8000)) && !bounds_in_range(range_bounds,camera_x,camera_y)) {
   ++render_stats.distance_culled;
  } else if(use_bounds && check_bounds && !bounds_visible(ref)) {
   /* The near child has already closed this subtree's screen interval. */
  } else if(USE_STAIR_PACKETS && !(ref&0x8000) && map_node_packet[ref] &&
            draw_stair_packet(ref,pvs)) {
   /* Complete subtree consumed in its compiler-proved front-to-back order. */
  } else if(ref&0x8000) {
   const MapLeaf *l=&map_leaves[ref&0x7fff]; unsigned i;
   if(!pvs || (pvs[l->sector/8]&(1u<<(l->sector&7)))) {
    ++render_stats.leaves;
    for(i=0;i<l->count && open_columns;i++) draw_seg(l->first+i);
   } else ++render_stats.culled;
  } else {
   const MapNode *n=&map_nodes[ref];
   unsigned side=mul_s16(n->dx,camera_y-n->y)-mul_s16(n->dy,camera_x-n->x)>0;
   /* Compiler proves depth<=60. Stack bound independent of map size. */
   stack[sp++]=n->child[side^1]; ref=n->child[side];
   check_bounds=0;
   continue;
  }
  if(!sp || !open_columns) break;
  ref=stack[--sp];check_bounds=1;
 }
 /* Quantized split edges or a near-plane aperture can leave uncovered rays.
  * In that case PVS may hide geometry the unfiltered rasterizer would paint.
  * Redraw once without PVS rather than silently changing the reference image.
  * Recursion is strictly one extra call; the second call has use_pvs=0. */
 if(use_pvs && open_columns) {
  uint32_t culled=render_stats.culled;
  render_options(p,0,use_bounds); render_stats.fallbacks=1; render_stats.culled=culled;
  return;
 }
 /* Fill any remaining portal aperture/void deterministically; no frame clear. */
#if PROFILE_STAGES >= 2
 uint32_t void_start=profile_clock_now();
 PROFILE_GEOMETRY_BEGIN(column_ticks);
#endif
 for(x=0;x<WIDTH;x+=RENDER_STEP) flat_plane(x,clip_top[x],clip_bottom[x],1);
#if PROFILE_STAGES >= 2
 PROFILE_GEOMETRY_END();
 surface_ticks+=profile_clock_now()-void_start;
#endif
}
#ifdef RENDER_TEST_REFERENCE
/* Test-only oracle: original classification and general portal loop. */
void render_stair_reference(const Player *p) {
 force_general=1;
 render_options(p,0,0);
 force_general=0;
}
#endif
void render_mode(const Player *p,int use_pvs) { render_options(p,use_pvs,1); }
void render(const Player *p) {
#if PROFILE_STAGES
 uint32_t start=profile_clock_now(); raster_ticks=0;
#if PROFILE_STAGES >= 2
 surface_ticks=traversal_ticks=flat_ticks=wall_ticks=0;
#if PROFILE_STAGES == 3
 transform_ticks=clipping_ticks=projection_ticks=column_ticks=0;
 profile_geometry_counter=0;
#endif
#endif
#endif
 render_mode(p,USE_PVS);
#if PROFILE_STAGES
#if PROFILE_STAGES >= 2
 uint32_t total=profile_clock_now()-start;
 raster_ticks=flat_ticks+wall_ticks;
 geometry_ticks=surface_ticks-raster_ticks;
 traversal_ticks=total-surface_ticks;
#if PROFILE_STAGES == 3
 column_ticks-=raster_ticks;
 /* Scope-entry/exit timer bookkeeping is geometry overhead too. Assign that
  * residual to transform/dispatch so the four fields sum to geometry_ticks. */
 transform_ticks+=geometry_ticks-(transform_ticks+clipping_ticks+projection_ticks+column_ticks);
#endif
#else
 geometry_ticks=profile_clock_now()-start-raster_ticks;
#endif
#endif
}
