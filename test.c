#include "portal.h"
#include "fixed_math.h"
#include "projection.h"
#include "edge_tracer.h"
#include "interpolation.h"
#include "visibility.h"
#include "stair_block.h"
#include "render_profile.h"
#if PROFILE_STAGES
volatile uint32_t vblank_counter;
#if PROFILE_STAGES == 3
/* Assembly clock shim; C uses the inline reference clock. */
uint32_t profile_test_clock(void) __asm__("profile_clock_now");
uint32_t profile_test_clock(void) { return vblank_counter; }
#endif
#endif
#include "tile_flat_inline.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifdef RENDER_TEST_REFERENCE
extern void render_stair_reference(const Player *);
extern int render_test_disable_lod;
extern unsigned long render_test_lod_checks,render_test_lod_leaves;
extern unsigned long render_test_edge_columns;
extern unsigned long render_test_wall_edge_columns,render_test_solid_edge_columns,render_test_portal_edge_columns;
extern unsigned long render_test_stair_columns,render_test_packets,render_test_unclipped;
#endif
static uint8_t baseline[TILE_BYTES];
static uint32_t hash=2166136261u;
static unsigned poses,pruned,fallbacks,distance_pruned;
#if PRECOMPILED_LOD && defined(RENDER_TEST_REFERENCE)
static uint32_t lod_hash=2166136261u;
static unsigned lod_changed;
#endif
static void pose(Player p) {
 unsigned i;
#ifdef RENDER_TEST_REFERENCE
 render_test_disable_lod=1;
 render_stair_reference(&p);
#else
 render_options(&p,0,0);
#endif
 assert(render_stats.pixels==TILE_BYTES);
 memcpy(baseline,tiles,sizeof baseline);
 render_options(&p,0,0);
 assert(render_stats.pixels==TILE_BYTES);
 if(memcmp(baseline,tiles,sizeof baseline)) {
  fprintf(stderr,"Compiled stair mismatch x=%ld y=%ld angle=%u sector=%u\n",(long)(p.x/256),(long)(p.y/256),p.angle,p.sector);
  assert(0);
 }
 render_options(&p,0,1);
 if(memcmp(baseline,tiles,sizeof baseline)) {
  fprintf(stderr,"Bounds mismatch x=%ld y=%ld angle=%u sector=%u\n",(long)(p.x/256),(long)(p.y/256),p.angle,p.sector);
  assert(0);
 }
 render_mode(&p,1);
 assert(render_stats.pixels==TILE_BYTES);
 if(memcmp(baseline,tiles,sizeof baseline)) {
  fprintf(stderr,"PVS mismatch x=%ld y=%ld angle=%u sector=%u\n",(long)(p.x/256),(long)(p.y/256),p.angle,p.sector);
  assert(0);
 }
 pruned+=render_stats.culled; fallbacks+=render_stats.fallbacks;
 distance_pruned+=render_stats.distance_culled;
 for(i=0;i<TILE_BYTES;i++) { hash^=tiles[i]; hash*=16777619u; }
#if PRECOMPILED_LOD && defined(RENDER_TEST_REFERENCE)
 render_test_disable_lod=0;
 { unsigned long before=render_test_lod_leaves;
  render_mode(&p,1);
  assert(render_stats.pixels==TILE_BYTES);
  if(memcmp(baseline,tiles,sizeof baseline)) {
   assert(render_test_lod_leaves>before);
   if(!lod_changed) printf("lod_changed_pose x=%ld y=%ld angle=%u sector=%u\n",(long)(p.x/256),(long)(p.y/256),p.angle,p.sector);
   ++lod_changed;
  }
  for(i=0;i<TILE_BYTES;i++) { lod_hash^=tiles[i]; lod_hash*=16777619u; }
 }
 render_test_disable_lod=1;
#endif
 ++poses;
}
#if PRECOMPILED_LOD && defined(RENDER_TEST_REFERENCE)
static void precompiled_lod_checks(void) {
 unsigned leaf,angle; int found=0;
 render_test_disable_lod=0;
 for(leaf=0;leaf<map_info.leaves && !found;leaf++) {
  const MapLeaf *l=&map_leaves[leaf]; int32_t x=0,y=0; unsigned i;
  for(i=0;i<l->count;i++) {
   const MapSeg *s=&map_segs[l->first+i];
   x+=map_vertices[s->a].x+map_vertices[s->b].x;
   y+=map_vertices[s->a].y+map_vertices[s->b].y;
  }
  x/=(int)(l->count*2); y/=(int)(l->count*2);
  if(!world_contains(leaf,x,y) || map_sectors[l->sector].ceiling-map_sectors[l->sector].floor<48) continue;
  for(angle=0;angle<1024 && !found;angle+=128) {
   Player p={x*256,y*256,0,l->sector}; unsigned long before=render_test_lod_leaves;
   p.angle=(uint16_t)angle;
   render_mode(&p,1);
   if(render_stats.pixels==TILE_BYTES && render_test_lod_leaves>before) {
    memcpy(baseline,tiles,sizeof baseline);
    render_mode(&p,1);
    assert(render_stats.pixels==TILE_BYTES && render_test_lod_leaves>before);
    assert(!memcmp(baseline,tiles,sizeof baseline));
    found=1;
   }
  }
 }
 if(PRECOMPILED_LOD==512 && RENDER_DISTANCE==1024 && map_lod_group_count) assert(found);
 printf("precompiled_lod_groups=%u far_leaf_renders=%lu changed_poses=%u far_hash=%08lx\n",map_lod_group_count,render_test_lod_leaves,lod_changed,(unsigned long)lod_hash);
 render_test_disable_lod=1;
}
#endif
static void ppm(Player p,const char *path) {
 unsigned x,y; FILE *f=fopen(path,"wb"); assert(f);
 render_mode(&p,1); fprintf(f,"P6\n160 112\n255\n");
 for(y=0;y<HEIGHT;y++) for(x=0;x<WIDTH;x++) {
  unsigned c=pixel_at(x,y),j;
  const unsigned char shades[16]={0,20,36,72,48,96,112,255,128,144,160,176,192,136,192,255};
  for(j=0;j<6;j++) fputc(shades[c],f);
 }
 fclose(f);
}
static void edge_tracer_arithmetic(void) {
 /* Positive/negative slopes, every fractional phase, zero and extreme
  * word-sized height magnitudes. Compare each sample, not just endpoints. */
 static const int heights[]={-65535,-42560,-40,0,40,42560,65535};
 static const int slopes[]={-16385,-257,-17,-16,-15,-1,0,1,15,16,17,257,16385};
 unsigned h,s,f,i;
 for(h=0;h<sizeof heights/sizeof *heights;h++)
  for(s=0;s<sizeof slopes/sizeof *slopes;s++) for(f=0;f<16;f++) {
   int32_t inv=524288+(int)f;
   int q=slopes[s]>>4;
   unsigned rem=(unsigned)slopes[s]&15,frac=f;
   EdgeTracer e=edge_tracer_init(heights[h],(unsigned)inv>>4,q);
   for(i=0;i<30;i++) {
    unsigned carry;
    assert(edge_tracer_y(&e)==project_vertical_scaled(heights[h],(uint16_t)(inv>>4)));
    inv+=slopes[s];
    frac+=rem; carry=frac>>4; frac&=15;
    edge_tracer_advance(&e,carry);
   }
  }
 /* Wall traces can have much steeper slopes than the usual stair flight.
  * Compare random complete eligible spans, including fractional carries. */
 { uint32_t state=0x77106800u;
  for(unsigned trial=0;trial<10000;trial++) {
   state=state*1664525u+1013904223u;
   int height=(int)(state&131071)-65535;
   if(height>65535) height=65535;
   unsigned count=4+(state>>24)%37;
   state=state*1664525u+1013904223u;
   int32_t first=16+(int32_t)(state%1048560u);
   state=state*1664525u+1013904223u;
   int32_t end=16+(int32_t)(state%1048560u);
   int32_t step=(end-first)/(int)(count-1),inv=first;
   unsigned fraction=(unsigned)first&15,remainder=(unsigned)step&15;
   EdgeTracer e=edge_tracer_init(height,(unsigned)first>>4,step>>4);
   for(unsigned x=0;x<count;x++) {
    assert(inv>=16 && inv<=1048575);
    assert(edge_tracer_y(&e)==project_vertical_scaled(height,(uint16_t)(inv>>4)));
    inv+=step;
    fraction+=remainder;
    edge_tracer_advance(&e,fraction>>4); fraction&=15;
   }
  }
 }
}
static void distance_arithmetic(void) {
 MapBounds b={-100,-50,100,50,{0,0,0,0}};
 assert(bounds_in_range(&b,0,0));
 assert(bounds_in_range(&b,100,50));
#if RENDER_DISTANCE
 assert(bounds_in_range(&b,100+RENDER_DISTANCE,0));
 assert(!bounds_in_range(&b,101+RENDER_DISTANCE,0));
 assert(!bounds_in_range(&b,-101-RENDER_DISTANCE,0));
 assert(!bounds_in_range(&b,0,51+RENDER_DISTANCE));
 assert(!bounds_in_range(&b,100+RENDER_DISTANCE,50+RENDER_DISTANCE));
 for(int x=-2000;x<=2000;x+=53) for(int y=-2000;y<=2000;y+=59) {
  int64_t dx=x<b.minx?b.minx-x:x>b.maxx?x-b.maxx:0;
  int64_t dy=y<b.miny?b.miny-y:y>b.maxy?y-b.maxy:0;
  assert(bounds_in_range(&b,x,y)==(dx*dx+dy*dy<=(int64_t)RENDER_DISTANCE*RENDER_DISTANCE));
 }
#else
 assert(bounds_in_range(&b,30000,-30000));
#endif
}
static void projection_aspect(void) {
 int h; unsigned i;
 const uint16_t inverses[]={1,64,256,1024,8192,32768,65535};
 /* 16 world units at depth 128 occupy ten vertical display pixels,
  * matching five horizontal logical samples doubled on display. */
 assert(project_vertical_scaled(16*40,512)==HEIGHT/2-10);
 assert(project_vertical_scaled(-16*40,512)==HEIGHT/2+10);
 for(h=-1064;h<=1064;h++) for(i=0;i<sizeof inverses/sizeof inverses[0];i++) {
  int expected=HEIGHT/2-(int)((int64_t)h*80*inverses[i]/65536);
  assert(project_vertical_scaled(h*40,inverses[i])==expected);
 }
}
static void interpolation_arithmetic(void) {
 const unsigned magnitudes[]={0,1,15,16,255,256,1023,4095,4096,
                              16383,32767,32768,65534,65535};
 unsigned width,i; uint32_t random=0x12345678u;
 for(width=1;width<=SCREEN_WIDTH_LIMIT;width++) {
  assert(screen_width_inverse[width]==(1u<<28)/width);
  for(i=0;i<sizeof magnitudes/sizeof magnitudes[0];i++) {
   int32_t delta=(int32_t)magnitudes[i];
   int32_t expected=(int32_t)((int64_t)delta*4096/width);
   assert(inverse_depth_step(delta,width)==expected);
   assert(inverse_depth_step(-delta,width)==-expected);
  }
  /* Immediately around the native DIVU/software reciprocal boundary. */
  for(i=0;i<3;i++) {
   int32_t delta=(int32_t)(width*16u)+(int)i-1;
   if(delta<=65535) {
    int32_t expected=(int32_t)((int64_t)delta*4096/width);
    assert(inverse_depth_step(delta,width)==expected);
    assert(inverse_depth_step(-delta,width)==-expected);
   }
  }
 }
 for(i=0;i<100000;i++) {
  random=random*1664525u+1013904223u;
  int32_t delta=(int32_t)(random%131071u)-65535;
  random=random*1664525u+1013904223u;
  width=1+random%SCREEN_WIDTH_LIMIT;
  assert(inverse_depth_step(delta,width)==(int64_t)delta*4096/width);
 }
}
static void arithmetic_and_rom(void) {
 unsigned angle,v,i,j;
 const int32_t numerators[]={0,1,-1,65535,-65535,268431360,-268431360,INT32_MAX,INT32_MIN};
 const uint32_t divisors[]={1,16,255,256,1024,65535,65536,131073};
 for(i=0;i<sizeof numerators/sizeof numerators[0];i++) {
  assert(trunc_shift_s32(numerators[i],8)==numerators[i]/256);
  assert(trunc_shift_s32(numerators[i],10)==numerators[i]/1024);
 }
 for(int32_t n=-4097;n<=4097;n++) {
  assert(trunc_shift_s32(n,8)==n/256);
  assert(trunc_shift_s32(n,10)==n/1024);
 }
 for(i=0;i<sizeof numerators/sizeof numerators[0];i++)
  for(j=0;j<sizeof divisors/sizeof divisors[0];j++)
   assert(div_s32_positive(numerators[i],divisors[j])==(int64_t)numerators[i]/divisors[j]);
 for(angle=0;angle<1024;angle++) for(v=0;v<map_info.vertices;v++) {
  const MapRotation *r=&map_rotations[(angle&255)*map_rotation_stride+v];
  int32_t z=(angle&256)?r->u:r->z,u=(angle&256)?r->z:r->u;
  if((angle>>8)>=2) z=-z;
  if((((angle>>8)+1)&3)>=2) u=-u;
  assert(z==(int32_t)map_vertices[v].x*cos_table[angle]+(int32_t)map_vertices[v].y*sin_table[angle]);
  assert(u==(int32_t)map_vertices[v].y*cos_table[angle]-(int32_t)map_vertices[v].x*sin_table[angle]);
 }
}
static void bounds_reciprocal_arithmetic(void) {
 extern const uint16_t depth_inverse[16385];
 unsigned z,i;
 /* Reciprocal quantization contributes at most 6553*5/131072 < 1/4
  * pixel; truncation and halving contribute less than one pixel.
  * Thus existing two-pixel outward padding contains the true projection. */
 for(z=16;z<=16384;z++) {
  int samples[]={-6553,-6552,-3277,-17,-2,-1,0,1,2,17,3277,6552,6553};
  for(i=0;i<sizeof samples/sizeof samples[0];i++) {
   int u=samples[i];
   int q=height_product((int16_t)(u*5),depth_inverse[z])>>1;
   int64_t error=(int64_t)q*z-(int64_t)u*40;
   assert(error>-(int64_t)2*z && error<(int64_t)2*z);
  }
 }
}
static void reciprocal_arithmetic(void) {
 uint32_t d,state=0x12345678u;
 for(d=1;d<=65536;d++) {
  uint32_t values[]={0,1,d-1,d,d+1,65535,65536,0x7fffffffu,0x80000000u,0xffffffffu};
  unsigned i;
  for(i=0;i<sizeof values/sizeof values[0];i++)
   assert(div_u32(values[i],d)==values[i]/d);
  for(i=0;i<8;i++) {
   state=state*1664525u+1013904223u;
   assert(div_u32(state,d)==state/d);
  }
 }
}
static void mover_passages(void) {
 unsigned i,crossed=0;
 if(!map_open_movers) return;
 for(i=0;i<map_info.lines;i++) {
  const MapCollision *l=&map_collision[i];
  int mx,my,dx=0,dy=0,side;
  if(!(l->flags&MAP_COLLISION_LIFT_BYPASS)) continue;
  mx=l->x+l->dx/2; my=l->y+l->dy/2;
  if((l->dx<0?-l->dx:l->dx)>(l->dy<0?-l->dy:l->dy)) dy=2; else dx=2;
  for(side=-1;side<=1;side+=2) {
   int x=mx-dx*side,y=my-dy*side,tx=mx+dx*side,ty=my+dy*side;
   unsigned a=map_leaves[world_leaf(x,y)].sector,b=map_leaves[world_leaf(tx,ty)].sector;
   Player p;
   int ceiling,floor;
   if(a==b || !((a==l->front && b==(unsigned)l->back)||(b==l->front && a==(unsigned)l->back))) continue;
   ceiling=map_sectors[a].ceiling<map_sectors[b].ceiling?map_sectors[a].ceiling:map_sectors[b].ceiling;
   floor=map_sectors[a].floor>map_sectors[b].floor?map_sectors[a].floor:map_sectors[b].floor;
   if(ceiling-floor<48 || map_sectors[b].floor-map_sectors[a].floor<=24) continue;
   p=(Player){x*256,y*256,0,a};
   player_move(&p,(tx-x)*256,(ty-y)*256);
   assert(p.sector==b);
   ++crossed;
  }
 }
 assert(crossed>0);
}
static void packet_boundary_poses(void) {
#if defined(RENDER_TEST_REFERENCE) && STAIR_PACKETS && !COMPILED_VIS
 unsigned node,checked=0;
 for(node=0;node<map_info.nodes;node++) {
  const MapStairPacket *packet;
  const MapBounds *box;
  int axis_positions[7],lateral[3];
  unsigned a,b,angle;
  if(!map_node_packet[node]) continue;
  packet=&map_stair_packets[map_node_packet[node]-1]; box=&map_node_bounds[node];
  axis_positions[0]=packet->low-1; axis_positions[1]=packet->low;
  axis_positions[2]=packet->low+1; axis_positions[3]=(packet->low+packet->high)/2;
  axis_positions[4]=packet->high-1; axis_positions[5]=packet->high;
  axis_positions[6]=packet->high+1;
  lateral[0]=(packet->axis?box->minx:box->miny)+4;
  lateral[2]=(packet->axis?box->maxx:box->maxy)-4;
  lateral[1]=(lateral[0]+lateral[2])/2;
  for(a=0;a<7;a++) for(b=0;b<3;b++) {
   int x=packet->axis?lateral[b]:axis_positions[a];
   int y=packet->axis?axis_positions[a]:lateral[b];
   unsigned leaf=world_leaf(x,y),sector=map_leaves[leaf].sector;
   Player p={x*256,y*256,0,sector};
   if(!world_contains(leaf,x,y) || map_sectors[sector].ceiling-map_sectors[sector].floor<48) continue;
   for(angle=0;angle<1024;angle+=64) {
    p.angle=angle;
    render_stair_reference(&p);
    memcpy(baseline,tiles,sizeof baseline);
    render_options(&p,0,0);
    assert(render_stats.pixels==TILE_BYTES);
    assert(!memcmp(baseline,tiles,sizeof baseline));
    render_options(&p,0,1);
    assert(!memcmp(baseline,tiles,sizeof baseline));
    ++checked;
   }
  }
 }
 assert(checked>0);
#endif
}
static void stair_block_checks(void) {
#if defined(RENDER_TEST_REFERENCE) && STAIR_BLOCK && STAIR_PACKETS && !COMPILED_VIS
 extern unsigned long render_test_block_calls,render_test_block_columns;
 unsigned tested=0;
 /* Include the real benchmark and close approaches/sideways rotations, not
  * just the grid. Pixel comparison uses the independent general renderer. */
 for(int y=-3884;y<=-3868;y+=8) for(int x=2696;x<=2712;x+=8) {
  unsigned leaf=world_leaf(x,y),sector=map_leaves[leaf].sector;
  if(!world_contains(leaf,x,y)) continue;
  Player p={x*256,y*256,0,sector};
  for(unsigned angle=0;angle<1024;angle+=16) {
   p.angle=(uint16_t)angle;
   render_stair_reference(&p);
   assert(stair_block_calls==0);
   memcpy(baseline,tiles,sizeof baseline);
   render_options(&p,0,0);
   assert(render_stats.pixels==TILE_BYTES);
   assert(!memcmp(baseline,tiles,sizeof baseline));
   render_options(&p,0,1);
   assert(!memcmp(baseline,tiles,sizeof baseline));
   ++tested;
  }
 }
 Player benchmark={2704*256,-3876*256,64,map_leaves[world_leaf(2704,-3876)].sector};
 render(&benchmark);
 assert(stair_block_calls>0 && stair_block_columns>0 && stair_block_surfaces>1);
 assert(tested>0 && render_test_block_calls>0 && render_test_block_columns>0);
#endif
}
static void compiled_recipe_arithmetic(void) {
 unsigned i,steps=0;
 assert(sizeof(MapSegRender)==16);
 for(i=0;i<map_info.segs;i++) {
  const MapSeg *s=&map_segs[i];
  const MapSector *f=&map_sectors[s->front];
  const MapSector *b=s->back>=0?&map_sectors[s->back]:0;
  const MapSegRender *r=&map_seg_render[i];
  unsigned kind=MAP_RENDER_GENERAL;
  if(b && f->floor==b->floor && f->ceiling==b->ceiling) kind=MAP_RENDER_SKIP;
  else if(b && f->ceiling==b->ceiling && f->floor<b->floor && b->floor<f->ceiling) kind=MAP_RENDER_FLOOR_STEP;
  assert(r->kind==kind);
  assert(r->floor40==f->floor*40 && r->ceiling40==f->ceiling*40);
  assert(r->back_floor40==(b?b->floor*40:0));
  assert(r->shade==(f->light<96?4:f->light<160?5:f->light<224?13:14));
  steps+=kind==MAP_RENDER_FLOOR_STEP;
 }
 assert(steps>0);
}
static void span_writer_arithmetic(void) {
#if defined(__m68k__) && INLINE_FLAT
 static uint8_t actual[TILE_BYTES+16] __attribute__((aligned(4)));
 static uint8_t expected[TILE_BYTES+16];
 unsigned y,count,k,x,index;
 const unsigned columns[]={0,2,78};
 for(index=0;index<3;index++) for(y=0;y<8;y++) for(count=1;count<=HEIGHT-y;count++) {
  x=columns[index];
  memset(actual,0xa5,sizeof actual);
  memset(expected,0xa5,sizeof expected);
  for(k=y;k<y+count;k++) {
   unsigned j,pos=(k/8)*640+(k%8)*4+(x/4)*32+(x%4);
   for(j=0;j<RENDER_STEP;j++) expected[8+pos+j]=0x66;
  }
  tile_flat_inline(actual+8+(y/8)*640+(y%8)*4+(x/4)*32+(x%4),
                   count,y&7,RENDER_STEP==2?0x6666:0x66);
  assert(!memcmp(actual,expected,sizeof actual));
 }
#endif
}
#if PROFILE_STAGES == 3
static void geometry_profile_checks(void) {
 /* Exercise every NTSC physical scanline, including the aliased blanking
  * interval and the 32-bit timestamp rollover helper. */
 uint32_t previous=0;
 for(unsigned physical=0;physical<262*4;physical++) {
  unsigned line=physical%262;
  unsigned raw=line<=234?line:line-6;
  uint32_t epoch=physical/262+(line>=224);
  uint32_t stamp=profile_ntsc_stamp(epoch,raw);
  uint32_t monotonic=profile_clock_monotonic(previous,stamp);
  assert(monotonic>=previous);
  assert(monotonic<=physical+38 && physical+38-monotonic<=6);
  previous=monotonic;
 }
 assert(profile_clock_monotonic(UINT32_MAX-1,2)==2);
 assert(profile_clock_monotonic(10,9)==10);
 transform_ticks=clipping_ticks=projection_ticks=column_ticks=0;
 profile_geometry_counter=0;
 vblank_counter=100;
 PROFILE_GEOMETRY_PHASE(clipping_ticks); /* Unscoped oracle work is ignored. */
 assert(clipping_ticks==0);
 PROFILE_GEOMETRY_BEGIN(transform_ticks);
 vblank_counter=102;
 PROFILE_GEOMETRY_PHASE(clipping_ticks);
 vblank_counter=105;
 PROFILE_GEOMETRY_PHASE(projection_ticks);
 vblank_counter=109;
 PROFILE_GEOMETRY_PHASE(column_ticks);
 vblank_counter=114;
 PROFILE_GEOMETRY_END();
 assert(transform_ticks==2 && clipping_ticks==3 && projection_ticks==4 && column_ticks==5);
 assert(profile_geometry_counter==0);
 vblank_counter=120;
 PROFILE_GEOMETRY_END(); /* An early-return scope must not be counted twice. */
 assert(column_ticks==5);
 vblank_counter=UINT32_MAX-1;
 PROFILE_GEOMETRY_BEGIN(clipping_ticks);
 vblank_counter=1;
 PROFILE_GEOMETRY_END();
 assert(clipping_ticks==6); /* Unsigned VBlank rollover is exact. */
 vblank_counter=0;
 Player p=player_spawn();
 render(&p); /* All per-frame counters reset; the test clock is stationary. */
 assert(!(transform_ticks|clipping_ticks|projection_ticks|column_ticks));
 assert(!(geometry_ticks|surface_ticks|traversal_ticks|flat_ticks|wall_ticks));
 assert(profile_geometry_counter==0);
}
#endif
#if COMPILED_VIS
static void compiled_order_at(int x,int y) {
 static uint16_t expected[32768];
 uint16_t stack[64],ref=map_info.root;
 uint32_t region=map_render_root;
 unsigned sp=0,count=0,index=0;
 for(;;) {
  if(ref&0x8000) expected[count++]=ref&0x7fff;
  else {
   const MapNode *n=&map_nodes[ref];
   unsigned side=mul_s16(n->dx,y-n->y)-mul_s16(n->dy,x-n->x)>0;
   stack[sp++]=n->child[side^1];ref=n->child[side];continue;
  }
  if(!sp) break;
  ref=stack[--sp];
 }
 while(!(region&0x80000000u)) {
  const MapRenderLocate *loc=&map_render_locator[region];
  const MapNode *n=&map_nodes[loc->node];
  unsigned side=mul_s16(n->dx,y-n->y)-mul_s16(n->dy,x-n->x)>0;
  region=loc->child[side];
 }
 region&=0x7fffffffu;
 const MapRenderRange *r=&map_render_regions[region];
 const MapRenderMasks *ids=&map_render_region_masks[region];
 unsigned mask_id=RENDER_DISTANCE?ids->ranged:ids->facing;
 const uint8_t *mask=map_render_masks+(uint32_t)mask_id*map_render_mask_stride;
 for(unsigned i=0;i<r->count;i++) {
  const MapRenderRange *chunk=&map_render_chunks[map_render_region_chunks[r->first+i]];
  for(unsigned j=0;j<chunk->count;j++) {
   while(index<count && !(mask[expected[index]>>3]&(1u<<(expected[index]&7)))) ++index;
   assert(index<count);
   assert(map_render_chunk_leaves[chunk->first+j]==expected[index++]);
  }
 }
 while(index<count && !(mask[expected[index]>>3]&(1u<<(expected[index]&7)))) ++index;
 assert(index==count && count==map_info.leaves);

}
static void compiled_order_checks(void) {
 uint32_t state=0x68000u;
 for(unsigned i=0;i<10000;i++) {
  state=state*1664525u+1013904223u;
  int x=(int)(state%16385u)-8192;
  state=state*1664525u+1013904223u;
  int y=(int)(state%16385u)-8192;
  compiled_order_at(x,y);
 }
 /* Split ties and immediate integer neighbours, not only room interiors. */
 for(unsigned i=0;i<map_info.nodes;i++) {
  const MapNode *n=&map_nodes[i];
  for(int d=-1;d<=1;d++) {
   if(n->x+d>=-8192 && n->x+d<=8192 && n->y>=-8192 && n->y<=8192)
    compiled_order_at(n->x+d,n->y);
   if(n->y+d>=-8192 && n->y+d<=8192 && n->x>=-8192 && n->x<=8192)
    compiled_order_at(n->x,n->y+d);
  }
 }
 compiled_order_at(-8192,-8192);compiled_order_at(8192,8192);
 puts("Compiled ordering: 10000 random cameras, split ties/neighbours and domain corners PASS");
}
#endif
int main(int argc,char **argv) {
#if COMPILED_VIS
 compiled_order_checks();
#endif
#if PROFILE_STAGES == 3
 geometry_profile_checks();
#endif
 unsigned leaf,angle; Player p=player_spawn();
 arithmetic_and_rom();
 reciprocal_arithmetic();
 bounds_reciprocal_arithmetic();
 interpolation_arithmetic();
 edge_tracer_arithmetic();
 distance_arithmetic();
 projection_aspect();
 assert(world_validate());
 mover_passages();
 compiled_recipe_arithmetic();
 packet_boundary_poses();
 stair_block_checks();
 span_writer_arithmetic();
 assert(map_leaves[world_leaf(p.x/256,p.y/256)].sector==p.sector);
 if(argc>1) { ppm(p,argv[1]); return 0; }
 for(angle=0;angle<1024;angle+=16) { p.angle=angle; pose(p); }
 for(leaf=0;leaf<map_info.leaves;leaf++) {
  const MapLeaf *l=&map_leaves[leaf]; int32_t x=0,y=0; unsigned i;
  if(map_sectors[l->sector].ceiling-map_sectors[l->sector].floor<48) continue;
  for(i=0;i<l->count;i++) { const MapSeg *s=&map_segs[l->first+i]; x+=map_vertices[s->a].x+map_vertices[s->b].x; y+=map_vertices[s->a].y+map_vertices[s->b].y; }
  x/=(int)(l->count*2); y/=(int)(l->count*2);
  if(world_leaf(x,y)!=leaf || !world_contains(leaf,x,y)) continue;
  p=(Player){x*256,y*256,0,l->sector};
  for(angle=0;angle<1024;angle+=32) { p.angle=angle; pose(p); }
 }
 /* Map-wide grid adds positions away from leaf centroids. */
 { int x,y;
  for(y=-4860;y<=-2048;y+=113) for(x=-768;x<=3808;x+=113) {
   leaf=world_leaf(x,y);
   if(!world_contains(leaf,x,y)) continue;
   p=(Player){x*256,y*256,0,map_leaves[leaf].sector};
   if(map_sectors[p.sector].ceiling-map_sectors[p.sector].floor<48) continue;
   for(angle=0;angle<1024;angle+=128) { p.angle=angle; pose(p); }
  }
 }
 p=player_spawn();
 { unsigned i; for(i=0;i<512;i++) {
   player_move(&p,128,-64);
   assert(world_contains(world_leaf(p.x/256,p.y/256),p.x/256,p.y/256));
   assert(map_leaves[world_leaf(p.x/256,p.y/256)].sector==p.sector);
  }
 }
#if PRECOMPILED_LOD && defined(RENDER_TEST_REFERENCE)
 precompiled_lod_checks();
 if(PRECOMPILED_LOD==512 && RENDER_DISTANCE==1024 && map_lod_group_count) assert(lod_changed>0);
#endif
 if(map_open_movers) {
#if RENDER_DISTANCE == 1024 && RENDER_EYE_CULL
#if RENDER_STEP == 1
  assert(hash==0xd45ce752u);
#else
  assert(hash==0x2296b125u);
#endif
#endif
 }
 if(!map_open_movers) {
#if !RENDER_DISTANCE && !RENDER_EYE_CULL
#if RENDER_STEP == 1
 assert(hash==0x8c532257u);
#else
 assert(hash==0xa4fba0b5u);
#endif
#elif !RENDER_DISTANCE && RENDER_EYE_CULL
#if RENDER_STEP == 1
 assert(hash==0xd3ab9aa3u);
#else
 assert(hash==0xf6fb525bu);
#endif
#elif RENDER_DISTANCE == 1024 && RENDER_EYE_CULL
#if RENDER_STEP == 1
 assert(hash==0xd7e2a38eu);
#else
 assert(hash==0x699c55e9u);
#endif
#endif
 }
#if RENDER_DISTANCE
#if RENDER_DISTANCE == 1024
 assert(distance_pruned>0);
#endif
 assert(fallbacks==0);
#endif
#if defined(RENDER_TEST_REFERENCE) && PRECOMPILED_STAIRS
 assert(render_test_stair_columns>0);
#endif
#if defined(RENDER_TEST_REFERENCE) && STAIR_PACKETS && !COMPILED_VIS
 assert(render_test_packets>0);
 assert(render_test_unclipped>0);
 printf("stair_packets=%lu whole_frustum=%lu\n",render_test_packets,render_test_unclipped);
#endif
#if defined(RENDER_TEST_REFERENCE) && PRECOMPILED_STAIRS && STAIR_EDGES
 assert(render_test_edge_columns>0);
 printf("incremental_edge_columns=%lu\n",render_test_edge_columns);
#endif
#if defined(RENDER_TEST_REFERENCE) && WALL_EDGES
 assert(render_test_wall_edge_columns>0);
 assert(render_test_solid_edge_columns>0 && render_test_portal_edge_columns>0);
 printf("wall_edge_columns=%lu solid=%lu portal=%lu\n",render_test_wall_edge_columns,
        render_test_solid_edge_columns,render_test_portal_edge_columns);
#endif
#if defined(RENDER_TEST_REFERENCE) && STAIR_BLOCK && STAIR_PACKETS && !COMPILED_VIS
 {
  extern unsigned long render_test_block_calls,render_test_block_columns;
  assert(render_test_block_calls>0 && render_test_block_columns>0);
  printf("stair_blocks=%lu block_surface_columns=%lu\n",render_test_block_calls,render_test_block_columns);
 }
#endif
#if defined(RENDER_TEST_REFERENCE) && COMPILED_VIS
 extern unsigned long render_test_list_frames,render_test_list_leaves;
 assert(render_test_list_frames>0 && render_test_list_leaves>0);
 printf("compiled_list_frames=%lu leaves=%lu\n",render_test_list_frames,render_test_list_leaves);
#endif
 printf("poses=%u pvs_culled_leaves=%u fallback_frames=%u distance_culled=%u hash=%08lx\n",poses,pruned,fallbacks,distance_pruned,(unsigned long)hash);
 return 0;
}
