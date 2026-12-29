#include "portal.h"
#include "fixed_math.h"
void world_init(void) { /* All map data stays in ROM. */ }
int world_validate(void) { return map_precompiled_lod==PRECOMPILED_LOD && (!COMPILED_VIS || map_render_distance==RENDER_DISTANCE) && map_info.max_depth<=60 && map_info.sectors && map_info.leaves; }
static int side(int x,int y,const MapNode *n) {
 return mul_s16(n->dx,y-n->y)-mul_s16(n->dy,x-n->x)>0;
}
uint16_t world_leaf(int x,int y) {
 uint16_t ref=map_info.root;
 while(!(ref&0x8000)) { const MapNode *n=&map_nodes[ref]; ref=n->child[side(x,y,n)]; }
 return ref&0x7fff;
}
int world_contains(uint16_t leaf,int x,int y) {
 const MapLeaf *l=&map_leaves[leaf]; unsigned i;
 for(i=0;i<l->count;i++) {
  const MapSeg *s=&map_segs[l->first+i];
  const MapVertex *a=&map_vertices[s->a],*b=&map_vertices[s->b];
  if(mul_s16(b->x-a->x,y-a->y)-mul_s16(b->y-a->y,x-a->x)>0) return 0;
 }
 return 1;
}
Player player_spawn(void) {
 Player p={map_info.spawn_x*256,map_info.spawn_y*256,map_info.spawn_angle,map_info.spawn_sector};
 return p;
}
/* Point-player static collision, substeps <=2 units. No radius/actors/dynamics.
 * Cross every line, not only leaf endpoint: avoids walking through thin walls.
 */
static int try_move(Player *p,int32_t x,int32_t y) {
 int ox=p->x/256,oy=p->y/256,nx=x/256,ny=y/256;
 unsigned i; uint16_t leaf,sector;
 if(nx < -8192 || nx > 8192 || ny < -8192 || ny > 8192) return 0;
 for(i=0;i<map_info.lines;i++) {
  const MapCollision *l=&map_collision[i];
  int ex=l->x+l->dx,ey=l->y+l->dy;
  int minx=l->x<ex?l->x:ex,maxx=l->x>ex?l->x:ex;
  int miny=l->y<ey?l->y:ey,maxy=l->y>ey?l->y:ey;
  int32_t a,b,c,d;
  if((ox<minx && nx<minx)||(ox>maxx && nx>maxx)||(oy<miny && ny<miny)||(oy>maxy && ny>maxy)) continue;
  a=mul_s16(l->dx,oy-l->y)-mul_s16(l->dy,ox-l->x);
  b=mul_s16(l->dx,ny-l->y)-mul_s16(l->dy,nx-l->x);
  if((a<0 && b<0)||(a>0 && b>0)) continue;
  c=mul_s16(nx-ox,l->y-oy)-mul_s16(ny-oy,l->x-ox);
  d=mul_s16(nx-ox,ey-oy)-mul_s16(ny-oy,ex-ox);
  if((c<0 && d<0)||(c>0 && d>0)) continue;
  if(l->back<0 || (l->flags&1)) return 0;
  { const MapSector *f=&map_sectors[l->front],*q=&map_sectors[l->back];
    int floor=f->floor>q->floor?f->floor:q->floor;
    int ceil=f->ceiling<q->ceiling?f->ceiling:q->ceiling;
    if(ceil-floor<48 || (!(l->flags&MAP_COLLISION_LIFT_BYPASS)
       && floor-map_sectors[p->sector].floor>24)) return 0;
  }
 }
 leaf=world_leaf(nx,ny); sector=map_leaves[leaf].sector;
 if(!world_contains(leaf,nx,ny) || map_sectors[sector].ceiling-map_sectors[sector].floor<48) return 0;
 p->x=x; p->y=y; p->sector=sector; return 1;
}
void player_move(Player *p,int32_t dx,int32_t dy) {
 int32_t ax=dx<0?-dx:dx,ay=dy<0?-dy:dy;
 unsigned n=(unsigned)((ax>ay?ax:ay)/512)+1,i;
 /* Caller integration caps elapsed time, also reject abusive host inputs. */
 if(n>128) return;
 dx=div_s32_positive(dx,n); dy=div_s32_positive(dy,n);
 for(i=0;i<n;i++) {
  if(!try_move(p,p->x+dx,p->y+dy)) {
   (void)try_move(p,p->x+dx,p->y);
   (void)try_move(p,p->x,p->y+dy);
  }
 }
}
