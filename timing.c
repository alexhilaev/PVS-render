#include "portal.h"
extern const uint16_t decimal_digits[1000];
/* Plain debug text: R=render ticks, D=upload/present ticks, F=frame ticks,
 * H=50/60 Hz. PROFILE_STAGES=2 reuses R/D/F/H for traversal/setup/flats/walls.
 * Mode 3 uses scanline units; other modes use VBlanks. Not FPS. */
static const uint8_t glyph[14][5]={
    {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},
    {7,4,7,1,7},{7,4,7,5,7},{7,1,1,1,1},{7,5,7,5,7},{7,5,7,1,7},
    {6,5,6,5,5}, /* R */ {6,5,5,5,6}, /* D */
    {7,4,6,4,4}, /* F */ {5,5,7,5,5}  /* H */
};
static void character(unsigned x,unsigned c) {
    unsigned y,b;
    for(y=0;y<7;y++) for(b=0;b<4;b++) {
        unsigned offset=(x+b)/4*32+y*4+(x+b)%4;
        tiles[offset]=(y>0 && y<6 && b<3 && (glyph[c][y-1]&(4u>>b)))?0x77:0x11;
    }
}
void timing_draw(uint32_t r,uint32_t d,uint32_t f,unsigned hz) {
    uint32_t values[4]={r,d,f,hz};
    unsigned i;
    for(i=0;i<4;i++) {
        unsigned x=i*20,v=values[i]>999?999:values[i];
        unsigned digits=decimal_digits[v];
        character(x,10+i);
        character(x+4,digits>>8);
        character(x+8,(digits>>4)&15);
        character(x+12,digits&15);
    }
}
