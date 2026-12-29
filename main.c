#include "portal.h"
#include "render_config.h"
#include "presentation.h"
#include "fixed_math.h"
#include "render_profile.h"
#if DISPLAY_SCALE == 2
static uint8_t display_tiles[SCALED_TILE_BYTES] __attribute__((aligned(4)));
#endif
#ifndef TIMING_HUD
#define TIMING_HUD 1
#endif
#ifndef BENCHMARK_SCENE
#define BENCHMARK_SCENE 0
#endif
extern void timing_draw(uint32_t,uint32_t,uint32_t,unsigned);
extern void vdp_init(void),vdp_setup_tilemap(void);
extern void vdp_load_palette(const uint16_t *);
extern void vdp_dma_tiles(const uint32_t *,uint16_t);
extern uint8_t read_joypad(void);
extern volatile uint32_t vblank_counter;
/* Inspect these symbols in the emulator debugger for completed frame timings. */
volatile uint32_t rendered_frames, frame_ticks, render_ticks, upload_ticks, input_ticks, pad_state;
volatile uint32_t cpu_render_ticks,scale_ticks;
static const uint16_t palette[16]={
    0,0x0222,0x0244,0x0888,0x0444,0x0666,0x0777,0x0eee,
    0x000e,0x0eca,0x0688,0x0466,0x088a,0x0aaa,0x0ccc,0x0eee
};
int main(void) {
    world_init();
    if(!world_validate()) for(;;) {}
    vdp_init(); vdp_load_palette(palette); vdp_setup_tilemap();
    Player p=player_spawn();
#if BENCHMARK_SCENE == 2
    /* Visually verified stair-heavy approach for repeatable A/B timing. */
    p.x=2704*256; p.y=-3876*256; p.angle=64;
    p.sector=map_leaves[world_leaf(2704,-3876)].sector;
#elif BENCHMARK_SCENE == 3
    /* Representative non-stair view: quarter turn from the normal spawn. */
    p.angle=(p.angle+256)&1023;
#elif BENCHMARK_SCENE == 4
    /* First half-resolution image change with the one-riser far proxy. */
    p.x=3008*256; p.y=-4024*256; p.angle=256;
    p.sector=map_leaves[world_leaf(3008,-4024)].sector;
#endif
#if BENCHMARK_SCENE == 0
    uint32_t previous=vblank_counter;
#endif
    unsigned hz=(*(volatile uint8_t *)0xA10001&0x40)?50:60;
    (void)hz;
    for(;;) {
        uint32_t start=vblank_counter;
#if BENCHMARK_SCENE == 0
        uint32_t elapsed=start-previous;
        previous=start;
        if(elapsed<1) elapsed=1;
        if(elapsed>12) elapsed=12;
        uint8_t pad=read_joypad();
        pad_state=pad;
        int turn=(int)div_u32(elapsed*128,hz);
        if(pad&4) p.angle=(p.angle+turn)&1023;
        if(pad&8) p.angle=(p.angle-turn)&1023;
        int32_t speed=(int32_t)div_u32(elapsed*80*256,hz);
        int32_t dx=trunc_shift_s32(cos_table[p.angle]*speed,14);
        int32_t dy=trunc_shift_s32(sin_table[p.angle]*speed,14);
        if(pad&1) player_move(&p,dx,dy);
        if(pad&2) player_move(&p,-dx,-dy);
        if(pad&64) player_move(&p,-dy,dx);
        if(pad&32) player_move(&p,dy,-dx);
        if(pad&128) p=player_spawn();

#endif
        uint32_t render_start=vblank_counter;
        input_ticks=render_start-start;
        render(&p);
#if TIMING_HUD
#if PROFILE_STAGES == 3
        timing_draw(transform_ticks,clipping_ticks,projection_ticks,column_ticks);
#elif PROFILE_STAGES == 2
        timing_draw(traversal_ticks,geometry_ticks,flat_ticks,wall_ticks);
#elif PROFILE_STAGES == 1
        timing_draw(geometry_ticks,raster_ticks,frame_ticks,render_stats.segs);
#elif SCALE_TIMING
        timing_draw(cpu_render_ticks,scale_ticks,frame_ticks,hz);
#else
        timing_draw(render_ticks,upload_ticks,frame_ticks,hz);
#endif
#endif
        uint32_t scale_start=vblank_counter;
#if DISPLAY_SCALE == 2
        presentation_scale2(display_tiles,tiles);
#endif
        uint32_t drawn=vblank_counter;
        cpu_render_ticks=scale_start-render_start;
        scale_ticks=drawn-scale_start;
#if DISPLAY_SCALE == 2
        vdp_dma_tiles((const uint32_t *)(const void *)display_tiles,SCALED_TILE_BYTES);
#else
        vdp_dma_tiles((const uint32_t *)(const void *)tiles,TILE_BYTES);
#endif
        render_ticks=drawn-render_start;
        upload_ticks=vblank_counter-drawn;
        frame_ticks=vblank_counter-start;
        ++rendered_frames;
    }
}
