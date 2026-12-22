#include "portal.h"
#include "fixed_math.h"
#include "projection.h"
#ifndef USE_PVS
#define USE_PVS 1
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
 *z=(rz-camera_z)/1024; *u=(ru-camera_u)/1024;
}
static unsigned open_columns;
#ifdef PROFILE_STAGES
extern volatile uint32_t vblank_counter;
volatile uint32_t raster_ticks,geometry_ticks;
#endif
static unsigned offset(unsigned x,unsigned y) {
 return tile_rows[y]+tile_columns[x];
}
uint8_t pixel_at(unsigned x,unsigned y) { return tiles[offset(x,y)]&15; }
static inline __attribute__((always_inline)) void flat(int x,int a,int b,unsigned color) {
 if(a>=b) return;
 render_stats.pixels+=(unsigned)(b-a)*RENDER_STEP;
#ifdef __m68k__
#if RENDER_STEP == 2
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
  t=(int32_t)a*4096/(a-b);
  *u+=(int32_t)(*v-*u)*t/4096;
  *z+=(int32_t)(*w-*z)*t/4096;
 } else if(b<0) {
  t=(int32_t)b*4096/(b-a);
  *v+=(int32_t)(*u-*v)*t/4096;
  *w+=(int32_t)(*z-*w)*t/4096;
 }
 return 1;
}
/* Exact offline vertex rotations; only the camera translation is dynamic. */
static __attribute__((noinline)) void draw_seg(const MapSeg *s) {
 const MapVertex *a=&map_vertices[s->a],*b=&map_vertices[s->b];
 int u,v,z,w,sx,tx,iz,iw,lo,hi,x,solid;
 int fc,ff,bc_scaled=0,bf_scaled=0;
 unsigned shade;
 int32_t inv,step;
 const MapSector *front=&map_sectors[s->front],*back=0;
 /* Uniform flat planes need no separator between identical height volumes.
  * Blocking lines still collide, but an untextured two-sided middle is absent. */
 if(s->back>=0 && front->floor==map_sectors[s->back].floor &&
    front->ceiling==map_sectors[s->back].ceiling) return;
 if(mul_s16(b->x-a->x,camera_y-a->y)-mul_s16(b->y-a->y,camera_x-a->x)>=0) return;
 rotate_point(s->a,&u,&z); rotate_point(s->b,&v,&w);
 if(z<1 && w<1) return;
 if(!clip_plane(&u,&z,&v,&w,z-1,w-1)) return;
 if(!clip_plane(&u,&z,&v,&w,z+u,w+v)) return;
 if(!clip_plane(&u,&z,&v,&w,z-u,w-v)) return;
 if(z<1 || w<1) return;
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
 step=div_s32_positive((int32_t)(iw-iz)*4096,(unsigned)(tx-sx));
 inv=iz*16+((int32_t)(lo*256+RENDER_STEP*128-sx)*step)/256;
 step*=RENDER_STEP;
 solid=s->back<0;
 if(!solid) {
  back=&map_sectors[s->back];
  solid=back->floor>=front->ceiling || back->ceiling<=front->floor || back->floor>=back->ceiling;
  bc_scaled=(back->ceiling-eye)*40; bf_scaled=(back->floor-eye)*40;
 }
 fc=(front->ceiling-eye)*40; ff=(front->floor-eye)*40;
 shade=front->light<96?4:front->light<160?5:front->light<224?13:14;
 ++render_stats.segs;
#ifdef PROFILE_STAGES
 uint32_t raster_start=vblank_counter;
#endif
 for(x=lo;x<hi;x+=RENDER_STEP,inv+=step) {
  int top=clip_top[x],bottom=clip_bottom[x],yc,yf,iv;
  if(top>=bottom) continue;
  iv=clamp(inv/16,1,65535);
  yc=clamp(screen_y(fc,iv),top,bottom);
  yf=clamp(screen_y(ff,iv),yc,bottom);
  flat(x,top,yc,3); flat(x,yf,bottom,2);
  if(solid) {
   flat(x,yc,yf,shade);
   clip_top[x]=clip_bottom[x]=0; --open_columns;
  } else {
   int bc=clamp(screen_y(bc_scaled,iv),yc,yf);
   int bf=clamp(screen_y(bf_scaled,iv),bc,yf);
   flat(x,yc,bc,shade); flat(x,bf,yf,shade);
   clip_top[x]=(int16_t)bc; clip_bottom[x]=(int16_t)bf;
   if(bc>=bf) --open_columns;
  }
  ++render_stats.columns;
 }
#ifdef PROFILE_STAGES
 raster_ticks+=vblank_counter-raster_start;
#endif
}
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
 lo=40-div_s32_positive((int32_t)u*40,(unsigned)z);hi=40-div_s32_positive((int32_t)v*40,(unsigned)w);
 if(lo>hi) { x=lo;lo=hi;hi=x; }
 lo=clamp(lo-2,0,WIDTH);hi=clamp(hi+3,0,WIDTH);
 lo=lo/RENDER_STEP*RENDER_STEP;
 for(x=lo;x<hi;x+=RENDER_STEP) if(clip_top[x]<clip_bottom[x]) return 1;
 return 0;
}
void render_options(const Player *p,int use_pvs,int use_bounds) {
 uint16_t stack[64],ref=map_info.root; unsigned sp=0,x;
 int check_bounds=0;
 const uint8_t *pvs=0;
 render_stats=(RenderStats){0};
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
 for(;;) {
  if(use_bounds && check_bounds && !bounds_visible(ref)) {
   /* The near child has already closed this subtree's screen interval. */
  } else if(ref&0x8000) {
   const MapLeaf *l=&map_leaves[ref&0x7fff]; unsigned i;
   if(!pvs || (pvs[l->sector/8]&(1u<<(l->sector&7)))) {
    ++render_stats.leaves;
    for(i=0;i<l->count && open_columns;i++) draw_seg(&map_segs[l->first+i]);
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
 for(x=0;x<WIDTH;x+=RENDER_STEP) flat(x,clip_top[x],clip_bottom[x],1);
}
void render_mode(const Player *p,int use_pvs) { render_options(p,use_pvs,1); }
void render(const Player *p) {
#ifdef PROFILE_STAGES
 uint32_t start=vblank_counter; raster_ticks=0;
#endif
 render_mode(p,USE_PVS);
#ifdef PROFILE_STAGES
 geometry_ticks=vblank_counter-start-raster_ticks;
#endif
}
