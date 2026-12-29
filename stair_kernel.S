#ifndef DRAW_PLANES
#define DRAW_PLANES 1
#endif
#ifndef RENDER_STEP
#define RENDER_STEP 1
#endif
#if RENDER_STEP == 2
#define STORE move.w
#else
#define STORE move.b
#endif
/* Register-resident exact products d4/d5/d6; d7 is DBRA count.
 * a2/a3 aperture pointers, a4 tile column, a5 ABI state, a6 row table.
 * d0-d3/a0-a1 scratch across the private span writer. No writable code.
 * See stair_kernel.h for state offsets and entry preconditions. */
.text
.align 2
.macro profiled_span counter
#if PROFILE_STAGES >= 2
 cmp.w %d0,%d1
 ble .Lprofile_empty\@
#if PROFILE_STAGES == 3
 movem.l %d0-%d2/%a0-%a1,-(%sp)
 jsr profile_clock_now
 move.l %d0,%d3
 movem.l (%sp)+,%d0-%d2/%a0-%a1
 move.l %d3,-(%sp)
 bsr .Lspan
 movem.l %d1-%d2/%a0-%a1,-(%sp)
 jsr profile_clock_now
 movem.l (%sp)+,%d1-%d2/%a0-%a1
#else
 move.l vblank_counter,-(%sp)
 bsr .Lspan
 move.l vblank_counter,%d0
#endif
 sub.l (%sp)+,%d0
 add.l %d0,\counter
.Lprofile_empty\@:
#else
 bsr .Lspan
#endif
.endm
/* Project with exact truncation of unsigned product >> 15. Products
 * >= 112<<15 are already outside the aperture; saturate before extracting
 * a word so even maximum unsigned word products cannot overflow it. */
.macro project product,sign
 move.w #112,%d0
 cmp.l #3670016,\product
 bhs .Lproject_cap\@
 move.l \product,%d0
 add.l %d0,%d0
 swap %d0
.Lproject_cap\@:
 tst.l \sign(%a5)
 bne .Lproject_negative\@
 neg.w %d0
.Lproject_negative\@:
 add.w #56,%d0
.endm
.macro clamp
 cmp.w %d1,%d0
 bge .Lclamp_low\@
 move.w %d1,%d0
.Lclamp_low\@:
 cmp.w %d2,%d0
 ble .Lclamp_high\@
 move.w %d2,%d0
.Lclamp_high\@:
.endm
.macro portal_kernel name,solid
.globl \name
.type \name,@function
\name:
 movem.l %d2-%d7/%a2-%a6,-(%sp)
 move.l 48(%sp),%a5
 move.l 48(%a5),%a2
 move.l 52(%a5),%a3
 move.l 56(%a5),%a4
 lea tile_rows,%a6
 move.l 0(%a5),%d4
 move.l 16(%a5),%d5
 .if !\solid
 move.l 32(%a5),%d6
 .endif
 move.w 60(%a5),%d7
 subq.w #1,%d7
.Lcolumn\@:
 move.w (%a2),%d1
 move.w (%a3),%d2
 cmp.w %d2,%d1
 bge .Ladvance\@
 move.w %d2,76(%a5)
 addq.w #1,72(%a5)
 project %d4,12
 clamp
 move.w %d0,(%a2)
 /* Ceiling: old top -> yc. */
 exg %d0,%d1
 move.w #0x3333,%d2
#if DRAW_PLANES
 profiled_span flat_ticks
#endif
 /* Floor: clamp floor edge to [yc, old bottom]. */
 move.w (%a2),%d1
 move.w 76(%a5),%d2
 project %d5,28
 clamp
 move.w %d0,78(%a5)
 move.w %d2,%d1
 move.w 66(%a5),%d2
#if DRAW_PLANES
 profiled_span flat_ticks
#endif
 .if \solid
 /* Solid middle: yc -> yf. Close exactly as the general oracle does. */
 move.w (%a2),%d0
 move.w 78(%a5),%d1
 clr.w (%a2)
 clr.w (%a3)
 addq.w #1,74(%a5)
 move.w 68(%a5),%d2
 profiled_span wall_ticks
 .else
 /* Riser: clamp to [yc, yf], store new aperture, paint bf -> yf. */
 move.w (%a2),%d1
 move.w 78(%a5),%d2
 project %d6,44
 clamp
 move.w %d0,(%a3)
 cmp.w (%a2),%d0
 bgt .Lopen\@
 addq.w #1,74(%a5)
.Lopen\@:
 move.w %d2,%d1
 move.w 68(%a5),%d2
 profiled_span wall_ticks
 .endif
.Ladvance\@:
 add.l 4(%a5),%d4
 add.l 20(%a5),%d5
 .if !\solid
 add.l 36(%a5),%d6
 .endif
 move.w 62(%a5),%d0
 add.w 64(%a5),%d0
 cmp.w #16,%d0
 blo .Lno_carry\@
 sub.w #16,%d0
 add.l 8(%a5),%d4
 add.l 24(%a5),%d5
 .if !\solid
 add.l 40(%a5),%d6
 .endif
.Lno_carry\@:
 move.w %d0,62(%a5)
 addq.l #RENDER_STEP,%a4
 move.l %a4,%d0
 and.w #3,%d0
 bne .Lsame_tile\@
 adda.w #28,%a4
.Lsame_tile\@:
 addq.l #(2*RENDER_STEP),%a2
 addq.l #(2*RENDER_STEP),%a3
 dbra %d7,.Lcolumn\@
 movem.l (%sp)+,%d2-%d7/%a2-%a6
 rts
.size \name,.-\name
.endm
portal_kernel stair_kernel,0
portal_kernel solid_kernel,1
/* Private tile-aware span: d0=start, d1=end, d2=replicated color.
 * Three spans share this writer and the resident row-table/column bases.
 * Full tile bands are unrolled, with no row tests between their stores. */
.Lspan:
 sub.w %d0,%d1
 ble .Lspan_done
 add.w %d1,70(%a5)
 move.w %d0,%d3
 and.w #7,%d3
 add.w %d0,%d0
 move.l %a4,%a0
 adda.w (%a6,%d0.w),%a0
#if SHORT_SPANS
 cmp.w #3,%d1
 bhi .Lspan_long
 move.w %d3,%d0
 add.w %d1,%d0
 cmp.w #8,%d0
 bhi .Lspan_long
 STORE %d2,(%a0)
 cmp.w #1,%d1
 beq .Lspan_done
 STORE %d2,4(%a0)
 cmp.w #2,%d1
 beq .Lspan_done
 STORE %d2,8(%a0)
 rts
.Lspan_long:
#endif
 tst.w %d3
 beq .Lbands
.Lhead:
 STORE %d2,(%a0)
 subq.w #1,%d1
 beq .Lspan_done
 addq.w #1,%d3
 cmp.w #8,%d3
 beq .Lnext_band
 addq.l #4,%a0
 bra .Lhead
.Lnext_band:
 adda.w #612,%a0
.Lbands:
 cmp.w #8,%d1
 blo .Ltail
 STORE %d2,(%a0)
 STORE %d2,4(%a0)
 STORE %d2,8(%a0)
 STORE %d2,12(%a0)
 STORE %d2,16(%a0)
 STORE %d2,20(%a0)
 STORE %d2,24(%a0)
 STORE %d2,28(%a0)
 subq.w #8,%d1
 beq .Lspan_done
 adda.w #640,%a0
 bra .Lbands
.Ltail:
 STORE %d2,(%a0)
 subq.w #1,%d1
 beq .Lspan_done
 addq.l #4,%a0
 bra .Ltail
.Lspan_done:
 rts
.section .note.GNU-stack,"",@progbits
