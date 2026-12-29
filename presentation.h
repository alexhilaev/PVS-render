#ifndef PRESENTATION_H
#define PRESENTATION_H
#include <stdint.h>
#define SCALED_TILE_BYTES 35840
/* Source remains the renderer's 160x112, 4-bpp, 20x14 tile image.
 * Destination is a 320x224, 40x28 tile image with nearest-neighbor 2x zoom. */
void presentation_scale2(uint8_t *dst,const uint8_t *src);
#endif
