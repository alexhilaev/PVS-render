#include "portal.h"
#include "stair_kernel.h"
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
extern const uint16_t tile_columns[80],tile_rows[112];
static uint32_t random_state=0x317ca921u;
static unsigned random_word(void) {
 random_state=random_state*1664525u+1013904223u;
 return random_state>>16;
}
static int clamp_y(int y,int lo,int hi) { return y<lo?lo:y>hi?hi:y; }
static uint8_t actual[TILE_BYTES+32] __attribute__((aligned(4)));
static uint8_t expected[TILE_BYTES+32] __attribute__((aligned(4)));
static void span(unsigned x,int a,int b,unsigned color) {
 for(;a<b;a++) for(unsigned j=0;j<RENDER_STEP;j++)
  expected[16+tile_rows[a]+tile_columns[x+j]]=(uint8_t)(color*17);
}
int main(void) {
 for(unsigned mode=0;mode<2;mode++) for(unsigned trial=0;trial<24000;trial++) {
  int16_t top[WIDTH+4],bottom[WIDTH+4],want_top[WIDTH+4],want_bottom[WIDTH+4];
  unsigned lo=random_word()%(WIDTH/RENDER_STEP-3)*RENDER_STEP;
  unsigned count=4+random_word()%((WIDTH-lo)/RENDER_STEP-3);
  unsigned inverse=16+(((uint32_t)random_word()*16+(random_word()&15))%1048560);
  int step=(int)random_word()-32768;
  if(trial%16==0) step=0;
  if(trial%32==0) inverse=1048575;
  int32_t last=(int32_t)inverse+step*(int)(count-1);
  if(last<16 || last>1048575) { --trial; continue; }
  int heights[3];
  for(unsigned j=0;j<3;j++) {
   heights[j]=(int)random_word();
   if(random_word()&1) heights[j]=-heights[j];
   /* Mix small edges around the viewport with maximum word products. */
   if(trial&1) heights[j]/=128;
   if(trial%32==0) heights[j]=j==1?-65535:65535;
   if(trial%32==1) heights[j]=j==1?65535:-65535;
  }
  for(unsigned x=0;x<WIDTH+4;x++) {
   top[x]=(int16_t)(random_word()%(HEIGHT+1));
   bottom[x]=(int16_t)(random_word()%(HEIGHT+1));
  }
  memcpy(want_top,top,sizeof top); memcpy(want_bottom,bottom,sizeof bottom);
  memset(actual,0xa5,sizeof actual); memset(expected,0xa5,sizeof expected);
  unsigned floor_color=1+random_word()%15,shade=1+random_word()%15;
  StairKernel k={
   .ceiling=edge_tracer_init(heights[0],inverse>>4,step>>4),
   .floor=edge_tracer_init(heights[1],inverse>>4,step>>4),
   .riser=edge_tracer_init(heights[2],inverse>>4,step>>4),
   .top=top+2+lo,.bottom=bottom+2+lo,.column=actual+16+tile_columns[lo],
   .count=(uint16_t)count,.fraction=(uint16_t)(inverse&15),
   .remainder=(uint16_t)((unsigned)step&15),
   .floor_color=(uint16_t)(floor_color*0x1111),.shade=(uint16_t)(shade*0x1111)
  };
  unsigned columns=0,closed=0,pixels=0;
  int32_t inv=(int32_t)inverse;
  for(unsigned x=lo;x<lo+count*RENDER_STEP;x+=RENDER_STEP,inv+=step) {
   int t=want_top[x+2],b=want_bottom[x+2];
   if(t>=b) continue;
   int yc=clamp_y(project_vertical_scaled(heights[0],(uint16_t)(inv>>4)),t,b);
   int yf=clamp_y(project_vertical_scaled(heights[1],(uint16_t)(inv>>4)),yc,b);
   int bf=clamp_y(project_vertical_scaled(heights[2],(uint16_t)(inv>>4)),yc,yf);
   if(mode) {
    span(x,t,yc,3); span(x,yf,b,floor_color); span(x,yc,yf,shade);
    pixels+=(unsigned)(b-t);
    want_top[x+2]=want_bottom[x+2]=0;
    columns++; closed++;
   } else {
    span(x,t,yc,3); span(x,yf,b,floor_color); span(x,bf,yf,shade);
    pixels+=(unsigned)(yc-t+b-bf);
    want_top[x+2]=(int16_t)yc; want_bottom[x+2]=(int16_t)bf;
    columns++; closed+=yc>=bf;
   }
  }
  if(mode) solid_kernel(&k);
  else stair_kernel(&k);
  assert(!memcmp(actual,expected,sizeof actual));
  assert(!memcmp(top,want_top,sizeof top));
  assert(!memcmp(bottom,want_bottom,sizeof bottom));
  assert(k.pixels==pixels && k.columns==columns && k.closed==closed);
 }
 puts("Fused m68k stair/solid kernels: 48000 randomized guarded aperture/span cases PASS");
 return 0;
}
