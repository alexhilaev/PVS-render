#include "portal.h"
#include "fixed_math.h"
#include "projection.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint8_t baseline[TILE_BYTES];
static uint32_t hash=2166136261u;
static unsigned poses,pruned,fallbacks;
static void pose(Player p) {
 unsigned i;
 render_options(&p,0,0);
 assert(render_stats.pixels==TILE_BYTES);
 memcpy(baseline,tiles,sizeof baseline);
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
 for(i=0;i<TILE_BYTES;i++) { hash^=tiles[i]; hash*=16777619u; }
 ++poses;
}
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
static void arithmetic_and_rom(void) {
 unsigned angle,v,i,j;
 const int32_t numerators[]={0,1,-1,65535,-65535,268431360,-268431360,INT32_MAX,INT32_MIN};
 const uint32_t divisors[]={1,16,255,256,1024,65535,65536,131073};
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
int main(int argc,char **argv) {
 unsigned leaf,angle; Player p=player_spawn();
 arithmetic_and_rom();
 projection_aspect();
 assert(world_validate());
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
#if RENDER_STEP == 1
 assert(hash==0x8c532257u);
#else
 assert(hash==0xa4fba0b5u);
#endif
 printf("poses=%u pvs_culled_leaves=%u fallback_frames=%u hash=%08lx\n",poses,pruned,fallbacks,(unsigned long)hash);
 return 0;
}
