#ifndef RENDER_STEP
#define RENDER_STEP 1
#endif
#if STAIR_BLOCK
#if RENDER_STEP == 2
#define STORE move.w
#else
#define STORE move.b
#endif
/* One column aperture lives in d4/d5 across ALL block surfaces.
 * d6=x, d7=remaining surfaces; a1=raster ABI, a2/a3=aperture pointers,
 * a4=tile column, a5=command cursor, a6=row table. No segment calls. */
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
.macro project offset
 move.l \offset(%a5),%d2
 move.w %d2,%d0
 tst.l %d2
 bpl .Lpositive\@
 neg.w %d0
.Lpositive\@:
 mulu.w 42(%a5),%d0
 cmp.l #3670016,%d0
 bhs .Lcap\@
 add.l %d0,%d0
 swap %d0
 bra .Lsign\@
.Lcap\@:
 move.w #112,%d0
.Lsign\@:
 tst.l %d2
 bmi .Lnegative\@
 neg.w %d0
.Lnegative\@:
 add.w #56,%d0
.endm
.macro clamp lo,hi
 cmp.w \lo,%d0
 bge .Llow\@
 move.w \lo,%d0
.Llow\@:
 cmp.w \hi,%d0
 ble .Lhigh\@
 move.w \hi,%d0
.Lhigh\@:
.endm
.globl stair_block_raster
.type stair_block_raster,@function
stair_block_raster:
 movem.l %d2-%d7/%a2-%a6,-(%sp)
 move.l 48(%sp),%a1
 move.l 4(%a1),%a2
 move.l 8(%a1),%a3
 move.l 12(%a1),%a4
 lea tile_rows,%a6
 move.w 16(%a1),%d6
.Lcolumn:
 move.w (%a2),%d4
 move.w (%a3),%d5
 cmp.w %d5,%d4
 bge .Lnext_column
 move.l (%a1),%a5
 move.w 20(%a1),%d7
 subq.w #1,%d7
.Lsurface:
 cmp.w 24(%a5),%d6
 blt .Lnext_surface
 cmp.w 26(%a5),%d6
 bge .Lnext_surface
 /* Lazy exact depth catch-up over columns skipped by occlusion. */
 move.w %d6,%d0
 sub.w 28(%a5),%d0
 beq .Ldepth_ready
#if RENDER_STEP == 2
 lsr.w #1,%d0
#endif
 move.l 4(%a5),%d1
 moveq #0,%d2
 move.w %d1,%d2
 mulu.w %d0,%d2
 swap %d1
 muls.w %d0,%d1
 swap %d1
 clr.w %d1
 add.l %d1,%d2
 add.l %d2,(%a5)
.Ldepth_ready:
 move.l (%a5),%d0
 move.l 4(%a5),%d1
 add.l %d1,(%a5)
 move.w %d6,%d1
 addq.w #RENDER_STEP,%d1
 move.w %d1,28(%a5)
 tst.l %d0
 ble .Linv_low
 cmp.l #1048576,%d0
 bge .Linv_high
 lsr.l #4,%d0
 bne .Linv_ready
.Linv_low:
 move.w #1,%d0
 bra .Linv_ready
.Linv_high:
 move.w #-1,%d0
.Linv_ready:
 move.w %d0,42(%a5)
 project 8
 clamp %d4,%d5
 move.w %d0,38(%a5)
 move.w %d0,%d1
 move.w %d4,%d0
 move.w #0x3333,%d2
 profiled_span flat_ticks
 project 12
 clamp 38(%a5),%d5
 move.w %d0,40(%a5)
 move.w %d5,%d1
 move.w 34(%a5),%d2
 profiled_span flat_ticks
 btst #0,31(%a5)
 beq .Lportal
 move.w 38(%a5),%d0
 move.w 40(%a5),%d1
 move.w 32(%a5),%d2
 profiled_span wall_ticks
 moveq #0,%d4
 moveq #0,%d5
 bra .Laccount
.Lportal:
 move.w 38(%a5),%d4
 btst #1,31(%a5)
 beq .Lno_upper
 project 16
 clamp %d4,40(%a5)
 move.w %d0,%d1
 exg %d0,%d4
 move.w 32(%a5),%d2
 profiled_span wall_ticks
.Lno_upper:
 move.w 40(%a5),%d5
 btst #2,31(%a5)
 beq .Laccount
 project 20
 clamp %d4,%d5
 move.w %d5,%d1
 move.w %d0,%d5
 move.w 32(%a5),%d2
 profiled_span wall_ticks
.Laccount:
 addq.w #1,24(%a1)
 btst #4,31(%a5)
 beq .Lnot_step
 addq.w #1,30(%a1)
.Lnot_step:
 tst.w 36(%a5)
 bne .Ltouched
 move.w #1,36(%a5)
 addq.w #1,28(%a1)
.Ltouched:
 cmp.w %d5,%d4
 bge .Lcommit_closed
.Lnext_surface:
 lea 44(%a5),%a5
 dbra %d7,.Lsurface
 bra .Lcommit
.Lcommit_closed:
 addq.w #1,26(%a1)
.Lcommit:
 move.w %d4,(%a2)
 move.w %d5,(%a3)
.Lnext_column:
 addq.w #RENDER_STEP,%d6
 cmp.w 18(%a1),%d6
 bge .Ldone
 addq.l #(2*RENDER_STEP),%a2
 addq.l #(2*RENDER_STEP),%a3
 addq.l #RENDER_STEP,%a4
 move.l %a4,%d0
 and.w #3,%d0
 bne .Lcolumn
 adda.w #28,%a4
 bra .Lcolumn
.Ldone:
 movem.l (%sp)+,%d2-%d7/%a2-%a6
 rts
.size stair_block_raster,.-stair_block_raster
/* Shared tile-span writer: d0=start, d1=end, d2=replicated color.
 * Only d0-d3/a0 are clobbered; aperture and block state stay resident. */
.Lspan:
 sub.w %d0,%d1
 ble .Lspan_done
 add.w %d1,22(%a1)
 move.w %d0,%d3
 and.w #7,%d3
 add.w %d0,%d0
 move.l %a4,%a0
 adda.w (%a6,%d0.w),%a0
#if SHORT_SPANS
 cmp.w #3,%d1
 bhi .Llong
 move.w %d3,%d0
 add.w %d1,%d0
 cmp.w #8,%d0
 bhi .Llong
 STORE %d2,(%a0)
 cmp.w #1,%d1
 beq .Lspan_done
 STORE %d2,4(%a0)
 cmp.w #2,%d1
 beq .Lspan_done
 STORE %d2,8(%a0)
 rts
.Llong:
#endif
 tst.w %d3
 beq .Lbands
.Lhead:
 STORE %d2,(%a0)
 subq.w #1,%d1
 beq .Lspan_done
 addq.w #1,%d3
 cmp.w #8,%d3
 beq .Lband_next
 addq.l #4,%a0
 bra .Lhead
.Lband_next:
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
#endif
.section .note.GNU-stack,"",@progbits
