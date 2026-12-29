#include "presentation.h"
#ifndef ASM_SCALER
#define ASM_SCALER 1
#endif
#if defined(__m68k__) && ASM_SCALER
extern void presentation_scale2_asm(uint8_t *,const uint8_t *);
void presentation_scale2(uint8_t *dst,const uint8_t *src) {
 presentation_scale2_asm(dst,src);
}
#else
extern const uint16_t scale2_pixels[256];
static inline void store_be32(uint8_t *dst,uint32_t value) {
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
 value=__builtin_bswap32(value);
#endif
 __builtin_memcpy(dst,&value,sizeof value);
}
void presentation_scale2(uint8_t *dst,const uint8_t *src) {
 unsigned ty,tx,row;
 uint8_t *band=dst;
 for(ty=0;ty<14;ty++,band+=2560) {
  uint8_t *tile=band;
  for(tx=0;tx<20;tx++,tile+=64) {
   uint8_t *out=tile;
   for(row=0;row<8;row++,src+=4,out+=8) {
    uint32_t left=((uint32_t)scale2_pixels[src[0]]<<16)|scale2_pixels[src[1]];
    uint32_t right=((uint32_t)scale2_pixels[src[2]]<<16)|scale2_pixels[src[3]];
    store_be32(out,left); store_be32(out+4,left);
    store_be32(out+32,right); store_be32(out+36,right);
    if(row==3) out+=1248; /* second destination tile row */
   }
  }
 }
}
#endif
