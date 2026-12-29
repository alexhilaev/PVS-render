#include "presentation.h"
#ifndef RENDER_STEP
#define RENDER_STEP 1
#endif
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static uint8_t source[8960],saved[8960];
static uint8_t guarded[SCALED_TILE_BYTES+16];
static unsigned pixel(const uint8_t *image,unsigned columns,unsigned x,unsigned y) {
 unsigned offset=((y/8)*columns+x/8)*32+(y%8)*4+(x%8)/2;
 return (image[offset]>>(x&1?0:4))&15;
}
int main(void) {
 unsigned i,x,y,pass; uint32_t hash=2166136261u;
 for(pass=0;pass<3;pass++) {
  for(i=0;i<sizeof source;i++)
   source[i]=(uint8_t)(pass==0?i:pass==1?0xa5:(i*73u+(i>>3)*19u));
#if RENDER_STEP == 2
  /* Geometry is paired; leave the first tile band arbitrary like the HUD. */
  for(i=640;i<sizeof source;i+=2) source[i+1]=source[i];
#endif
  memcpy(saved,source,sizeof source);
  memset(guarded,0xcc,sizeof guarded);
  presentation_scale2(guarded+8,source);
  assert(!memcmp(source,saved,sizeof source));
  for(i=0;i<8;i++) {
   assert(guarded[i]==0xcc);
   assert(guarded[SCALED_TILE_BYTES+8+i]==0xcc);
  }
  for(y=0;y<224;y++) for(x=0;x<320;x++)
   assert(pixel(guarded+8,40,x,y)==pixel(source,20,x/2,y/2));
  for(i=0;i<SCALED_TILE_BYTES;i++) { hash^=guarded[i+8];hash*=16777619u; }
 }
 printf("2x presentation: all pixels match; source/guards unchanged; hash=%08lx\n",(unsigned long)hash);
 return 0;
}
