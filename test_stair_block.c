#include "stair_block.h"
#include "projection.h"
#define PROFILE_CLOCK_TEST 1
#include "render_profile.h"
#if PROFILE_STAGES >= 2
/* Standalone raster tests have no VBlank interrupt source. */
volatile uint32_t vblank_counter,flat_ticks,wall_ticks;
#if PROFILE_STAGES == 3
uint32_t profile_test_clock(void) __asm__("profile_clock_now");
uint32_t profile_test_clock(void) { return vblank_counter; }
#endif
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>
extern const uint16_t tile_rows[112],tile_columns[80];
static uint8_t actual[TILE_BYTES+32] __attribute__((aligned(4))),expected[TILE_BYTES+32];
static uint32_t state=0x73281a4bu;
static unsigned random_word(void) { state=state*1664525u+1013904223u; return state>>16; }
static int bound(int v,int lo,int hi) { return v<lo?lo:v>hi?hi:v; }
static void span(unsigned x,int lo,int hi,unsigned color) {
 for(int y=lo;y<hi;y++) for(unsigned j=0;j<RENDER_STEP;j++)
  expected[16+tile_rows[y]+tile_columns[x+j]]=(uint8_t)color;
}
int main(void) {
 for(unsigned trial=0;trial<12000;trial++) {
  StairCommand commands[16],original[16];
  int16_t top[WIDTH+4],bottom[WIDTH+4],want_top[WIDTH+4],want_bottom[WIDTH+4];
  unsigned first=random_word()%(WIDTH/RENDER_STEP-1)*RENDER_STEP;
  unsigned last=first+(1+random_word()%((WIDTH-first)/RENDER_STEP))*RENDER_STEP;
  unsigned count=1+random_word()%16;
  for(unsigned i=0;i<count;i++) {
   StairCommand *c=&commands[i];
   c->lo=(int16_t)(first+random_word()%((last-first)/RENDER_STEP)*RENDER_STEP);
   c->hi=(int16_t)(c->lo+(1+random_word()%((last-c->lo)/RENDER_STEP))*RENDER_STEP);
   c->inv=(int32_t)(random_word()*32)-(int32_t)524288;
   c->step=(int32_t)(random_word()*16)-(int32_t)524288;
   if(trial%8==0) c->step=0;
   c->ceiling=(int)random_word()-32768;
   c->floor=(int)random_word()-32768;
   c->upper=(int)random_word()-32768;
   c->lower=(int)random_word()-32768;
   if(trial%16==0) { c->ceiling=65535; c->floor=-65535; c->upper=0; c->lower=65535; }
   if(trial%16==1) { c->ceiling=-131071; c->floor=131071; }
   c->flags=(uint16_t)(random_word()&31);
   c->shade=(uint16_t)((1+random_word()%15)*0x1111);
   c->floor_color=(uint16_t)((1+random_word()%15)*0x1111);
   c->touched=0; c->next_x=c->lo;
   c->saved_ceiling=c->saved_floor=0; c->saved_inverse=0;
  }
  memcpy(original,commands,sizeof commands);
  for(unsigned x=0;x<WIDTH+4;x++) {
   top[x]=(int16_t)(random_word()%(HEIGHT+1));
   bottom[x]=(int16_t)(random_word()%(HEIGHT+1));
  }
  memcpy(want_top,top,sizeof top); memcpy(want_bottom,bottom,sizeof bottom);
  memset(actual,0xa5,sizeof actual); memset(expected,0xa5,sizeof expected);
  unsigned pixels=0,columns=0,closed=0,segments=0,step_columns=0;
  for(unsigned x=first;x<last;x+=RENDER_STEP) {
   int t=want_top[x+2],b=want_bottom[x+2];
   if(t>=b) continue;
   for(unsigned i=0;i<count && t<b;i++) {
    StairCommand *c=&original[i];
    if((int)x<c->lo || (int)x>=c->hi) continue;
    int32_t inv=c->inv+c->step*(((int)x-c->lo)/RENDER_STEP);
    int iv=bound(trunc_shift_s32(inv,4),1,65535);
    int yc=bound(project_vertical_scaled(c->ceiling,(uint16_t)iv),t,b);
    int yf=bound(project_vertical_scaled(c->floor,(uint16_t)iv),yc,b);
    span(x,t,yc,0x3333); span(x,yf,b,c->floor_color);
    pixels+=(unsigned)(yc-t+b-yf);
    if(c->flags&MAP_STAIR_SOLID) {
     span(x,yc,yf,c->shade); pixels+=(unsigned)(yf-yc); t=b=0;
    } else {
     int bc=c->flags&MAP_STAIR_UPPER?bound(project_vertical_scaled(c->upper,(uint16_t)iv),yc,yf):yc;
     int bf=c->flags&MAP_STAIR_LOWER?bound(project_vertical_scaled(c->lower,(uint16_t)iv),bc,yf):yf;
     if(c->flags&MAP_STAIR_UPPER) { span(x,yc,bc,c->shade); pixels+=(unsigned)(bc-yc); }
     if(c->flags&MAP_STAIR_LOWER) { span(x,bf,yf,c->shade); pixels+=(unsigned)(yf-bf); }
     t=bc; b=bf;
    }
    if(!c->touched) { c->touched=1; ++segments; }
    ++columns; step_columns+=(c->flags&MAP_STAIR_STEP)!=0;
   }
   want_top[x+2]=(int16_t)t; want_bottom[x+2]=(int16_t)b;
   closed+=t>=b;
  }
  StairBlockRaster raster={commands,top+2+first,bottom+2+first,actual+16+tile_columns[first],
                           (uint16_t)first,(uint16_t)last,(uint16_t)count,0,0,0,0,0};
  stair_block_raster(&raster);
  assert(!memcmp(actual,expected,sizeof actual));
  assert(!memcmp(top,want_top,sizeof top) && !memcmp(bottom,want_bottom,sizeof bottom));
  assert(raster.pixels==pixels && raster.columns==columns && raster.closed==closed);
  assert(raster.segments==segments && raster.step_columns==step_columns);
 }
 puts("Whole-block m68k raster: 12000 guarded randomized multi-surface cases PASS");
 return 0;
}
