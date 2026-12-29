#ifndef RENDER_CONFIG_H
#define RENDER_CONFIG_H
#define VISUAL_PROFILE 0
#ifndef COMPILED_VIS
#define COMPILED_VIS 0
#endif
#ifndef PRECOMPILED_LOD
#define PRECOMPILED_LOD 0
#endif
#ifndef DRAW_PLANES
#define DRAW_PLANES 1
#endif
#if DRAW_PLANES != 0 && DRAW_PLANES != 1
#error DRAW_PLANES must be 0 or 1
#endif
#if PRECOMPILED_LOD < 0 || PRECOMPILED_LOD > 16384
#error PRECOMPILED_LOD must be between 0 and 16384
#endif
#if PRECOMPILED_LOD && !COMPILED_VIS
#error PRECOMPILED_LOD requires COMPILED_VIS=1
#endif
#ifndef WALL_EDGES
#define WALL_EDGES 0
#endif
#ifndef RENDER_EYE_CULL
#define RENDER_EYE_CULL 1
#endif
/* World-space radius; zero restores unlimited-distance rendering. */
#ifndef RENDER_DISTANCE
#define RENDER_DISTANCE 1024
#endif
#if RENDER_DISTANCE < 0 || RENDER_DISTANCE > 16384
#error RENDER_DISTANCE must be between 0 and 16384
#endif
#ifndef DISPLAY_SCALE
#define DISPLAY_SCALE 1
#endif
#if DISPLAY_SCALE != 1 && DISPLAY_SCALE != 2
#error DISPLAY_SCALE must be 1 or 2
#endif
#if DISPLAY_SCALE == 2
/* Full-screen presentation has no margins; one expanded VRAM image. */
#define VDP_MARGIN_BLANKING 0
#elif !defined(VDP_MARGIN_BLANKING)
#define VDP_MARGIN_BLANKING 1
#endif
#define VDP_VISIBLE_TOP 56
#define VDP_VISIBLE_BOTTOM 168
#define VDP_HINT_LINES 56
#define VDP_DMA_GUARD_LINES 11
#define STAGE_WAIT_ENABLED 1
#if DISPLAY_SCALE == 2
#define TILE_COLS 40
#define TILE_ROWS 28
#define TILE_COUNT 1120
#define VIEW_TILE_X 0
#define VIEW_TILE_Y 0
#define VRAM_BANK0 32
#define VRAM_BANK1 32
#else
#define TILE_COLS 20
#define TILE_ROWS 14
#define TILE_COUNT 280
#define VIEW_TILE_X 10
#define VIEW_TILE_Y 7
#define VRAM_BANK0 32
#define VRAM_BANK1 (32+8960)
#endif
#define VDP_BANK0_COMMAND 0x4020
#define VDP_BANK1_COMMAND (0x4000+VRAM_BANK1)
#endif
