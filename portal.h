#ifndef PORTAL_H
#define PORTAL_H
#include <stdint.h>
#include "map_format.h"
#define WIDTH 80
#ifndef RENDER_STEP
#define RENDER_STEP 1
#endif
#if RENDER_STEP != 1 && RENDER_STEP != 2
#error RENDER_STEP must be 1 or 2
#endif
#define HEIGHT 112
#define TILE_BYTES (WIDTH*HEIGHT)
#define EYE_HEIGHT 40
typedef struct { int32_t x,y; uint16_t angle,sector; } Player;
typedef struct { uint32_t leaves,segs,columns,pixels,culled,fallbacks,distance_culled; } RenderStats;
extern uint8_t tiles[TILE_BYTES];
extern RenderStats render_stats;
extern const int16_t sin_table[1024],cos_table[1024];
void world_init(void);
int world_validate(void);
Player player_spawn(void);
void player_move(Player *,int32_t,int32_t);
uint16_t world_leaf(int,int);
int world_contains(uint16_t,int,int);
void render(const Player *);
void render_options(const Player *,int,int);
void render_mode(const Player *,int);
uint8_t pixel_at(unsigned,unsigned);
#endif
