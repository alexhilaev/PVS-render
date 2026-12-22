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
extern const MapLeaf map_leaves[];
typedef struct { int16_t minx,miny,maxx,maxy; uint16_t corners[4]; } MapBounds;
typedef struct { int32_t z,u; } MapRotation;
extern const MapRotation map_rotations[];
extern const uint16_t map_rotation_stride;
extern const MapBounds map_node_bounds[],map_leaf_bounds[];
extern const MapNode map_nodes[];
extern const MapCollision map_collision[];
extern const uint8_t map_pvs[];
extern const MapInfo map_info;
#endif
