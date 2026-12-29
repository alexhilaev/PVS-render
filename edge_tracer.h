#ifndef EDGE_TRACER_H
#define EDGE_TRACER_H
#include "projection.h"
/* Dread-style additive height tracer, retaining our exact reciprocal
 * quantization. inv = 16*integer + fraction, step = 16*q + remainder.
 * A fraction carry adds one extra height, so no rounded endpoint slope
 * can accumulate a pixel error. Products intentionally use unsigned modulo
 * arithmetic; the product at every sampled column is a valid word product.
 * Caller proves every inv sample is in [16, 65535*16+15], and q fits s16. */
typedef struct {
 uint32_t product,delta;
 unsigned magnitude;
 int negative;
} EdgeTracer;
static inline EdgeTracer edge_tracer_init(int scaled,unsigned inverse,int q) {
 EdgeTracer e;
 e.magnitude=(uint16_t)(scaled<0?-scaled:scaled);
 e.negative=scaled<0;
 e.product=mul_u16((uint16_t)e.magnitude,(uint16_t)inverse);
 e.delta=mul_u16((uint16_t)e.magnitude,(uint16_t)(q<0?-q:q));
 if(q<0) e.delta=0u-e.delta;
 return e;
}
static inline int edge_tracer_y(const EdgeTracer *e) {
 int y=(int)(e->product>>15);
 return HEIGHT/2+(e->negative?y:-y);
}
static inline void edge_tracer_advance(EdgeTracer *e,unsigned carry) {
 e->product+=e->delta;
 if(carry) e->product+=e->magnitude;
}
#endif
