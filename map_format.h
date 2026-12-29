#ifndef MAP_FORMAT_H
#define MAP_FORMAT_H
#include <stdint.h>
/* Native big endian in ROM; generated C avoids host packing/endian assumptions. */
typedef struct { int16_t x,y; } MapVertex;
typedef struct { int16_t floor,ceiling; uint16_t light; } MapSector;
typedef struct { uint16_t a,b,front; int16_t back; uint16_t flags; } MapSeg;
typedef struct { uint16_t first,count,sector; } MapLeaf;
typedef struct { int16_t x,y,dx,dy; uint16_t child[2]; } MapNode;
typedef struct { int16_t x,y,dx,dy; uint16_t front; int16_t back; uint16_t flags; } MapCollision;
typedef struct {
 uint16_t vertices,sectors,segs,leaves,nodes,lines,pvs_stride,root,max_depth;
 int16_t spawn_x,spawn_y;
 uint16_t spawn_angle,spawn_sector;
} MapInfo;
extern const MapVertex map_vertices[];
extern const MapSector map_sectors[];
extern const MapSeg map_segs[];
/* Static render recipes parallel to map_segs; absolute heights scaled by 40.
 * The camera eye is subtracted at runtime. No visibility/order is baked in. */
#define MAP_RENDER_GENERAL 0
#define MAP_RENDER_SKIP 1
#define MAP_RENDER_FLOOR_STEP 2
typedef struct {
 int32_t ceiling40,floor40,back_floor40;
 uint16_t kind,shade;
} MapSegRender;
extern const MapSegRender map_seg_render[];
/* Exterior-view BSP packets: axis 0=x, 1=y. Orders are valid only strictly
 * outside [low,high]; limits enclose all subtree partitions and endpoints. */
typedef struct {
 int16_t low,high;
 uint16_t axis,count,first[2];
} MapStairPacket;
typedef struct { uint16_t leaf,first,count; } MapStairLeaf;
extern const MapStairPacket map_stair_packets[];
extern const MapStairLeaf map_stair_leaves[];
/* High bit means facing is proved at compile time; low 15 bits are seg ID. */
extern const uint16_t map_stair_segs[],map_node_packet[];
/* Whole-subtree stair blocks. Surface order includes enclosing walls and exits,
 * not only the risers. Vertex indices in surfaces are local to the block. */
#define MAP_STAIR_SOLID 1u
#define MAP_STAIR_UPPER 2u
#define MAP_STAIR_LOWER 4u
#define MAP_STAIR_FACING 8u
#define MAP_STAIR_STEP 16u
#define MAP_STAIR_BLOCK_LIMIT 64u
#define MAP_STAIR_VERTEX_LIMIT 64u
typedef struct {
 uint16_t first_vertex,vertices,first[2],count[2];
} MapStairBlock;
typedef struct {
 int32_t ceiling40,floor40,upper40,lower40;
 uint16_t a,b,leaf,seg,flags,shade;
} MapStairSurface;
extern const MapStairBlock map_stair_blocks[];
extern const MapStairSurface map_stair_surfaces[];
extern const uint16_t map_stair_vertices[];
extern const MapLeaf map_leaves[];
typedef struct { int16_t minx,miny,maxx,maxy; uint16_t corners[4]; } MapBounds;
typedef struct { int32_t z,u; } MapRotation;
extern const MapRotation map_rotations[];
extern const uint16_t map_rotation_stride;
extern const MapBounds map_node_bounds[],map_leaf_bounds[];
extern const MapNode map_nodes[];
/* Offline arrangement of all BSP split lines over integer camera coordinates
 * [-8192,8192]. Only one locator path executes per frame; high bit selects a
 * terminal region. Streams are two-level shared chunks, not a runtime tree. */
typedef struct { uint16_t node; uint32_t child[2]; } MapRenderLocate;
typedef struct { uint32_t first; uint16_t count; } MapRenderRange;
extern const MapRenderLocate map_render_locator[];
extern const MapRenderRange map_render_regions[],map_render_chunks[];
extern const uint16_t map_render_region_chunks[],map_render_chunk_leaves[];
extern const uint32_t map_render_root;
/* Far mesh is approximate; windows never become solid. Group zero: no LOD. */
typedef struct { int16_t minx,miny,maxx,maxy; } MapLodBounds;
extern const MapLodBounds map_lod_bounds[];
extern const uint16_t map_lod_leaf_group[],map_lod_segs[],map_precompiled_lod;
extern const MapRenderRange map_lod_ranges[];
extern const uint8_t map_lod_flags[];
extern const MapSector map_lod_sectors[];
extern const MapSegRender map_lod_render[];
extern const uint16_t map_lod_group_count;
typedef struct { uint16_t facing,ranged; } MapRenderMasks;
extern const MapRenderMasks map_render_region_masks[];
extern const uint8_t map_render_masks[];
extern const uint16_t map_render_mask_stride,map_render_distance;
extern const MapCollision map_collision[];
extern const uint8_t map_pvs[];
extern const uint16_t map_open_movers;
/* Compiler-owned collision flag: static lift bypass ignores step-up only. */
#define MAP_COLLISION_LIFT_BYPASS 0x8000u
extern const MapInfo map_info;
#endif
