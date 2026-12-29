#ifndef RENDER_STEP
#define RENDER_STEP 1
#endif
#if RENDER_STEP == 2
#define PAIRED_ROWS 1
#else
#define PAIRED_ROWS 0
#endif
    .text
    .global presentation_scale2_asm
| Fixed 20x14 -> 40x28 tile expansion; preserve the renderer source.
| Paired mode requires adjacent bytes equal below the first tile band.
| First band uses the generic path because the HUD writes individual bytes.
    .macro expand_row offset,paired
    .if \paired
    moveq #0,%d0
    move.b (%a1)+,%d0
    addq.l #1,%a1
    lsl.w #2,%d0
    move.l (%a2,%d0.w),%d1
    move.l %d1,\offset(%a0)
    move.l %d1,\offset+4(%a0)
    moveq #0,%d0
    move.b (%a1)+,%d0
    addq.l #1,%a1
    lsl.w #2,%d0
    move.l (%a2,%d0.w),%d1
    .else
    moveq #0,%d0
    move.b (%a1)+,%d0
    add.w %d0,%d0
    move.w (%a2,%d0.w),%d1
    swap %d1
    moveq #0,%d0
    move.b (%a1)+,%d0
    add.w %d0,%d0
    move.w (%a2,%d0.w),%d1
    move.l %d1,\offset(%a0)
    move.l %d1,\offset+4(%a0)
    moveq #0,%d0
    move.b (%a1)+,%d0
    add.w %d0,%d0
    move.w (%a2,%d0.w),%d1
    swap %d1
    moveq #0,%d0
    move.b (%a1)+,%d0
    add.w %d0,%d0
    move.w (%a2,%d0.w),%d1
    .endif
    move.l %d1,\offset+32(%a0)
    move.l %d1,\offset+36(%a0)
    .endm
presentation_scale2_asm:
    movem.l %d6-%d7/%a2,-(%sp)
    move.l 16(%sp),%a0
    move.l 20(%sp),%a1
#if RENDER_STEP == 2
    lea scale2_pairs,%a2
#else
    lea scale2_pixels,%a2
#endif
#if RENDER_STEP == 2
    | First eight source scanlines include independently drawn HUD pixels.
    lea scale2_pixels,%a2
    moveq #19,%d6
3:
    expand_row 0,0
    expand_row 8,0
    expand_row 16,0
    expand_row 24,0
    expand_row 1280,0
    expand_row 1288,0
    expand_row 1296,0
    expand_row 1304,0
    adda.w #64,%a0
    dbra %d6,3b
    adda.w #1280,%a0
    lea scale2_pairs,%a2
    moveq #12,%d7
#else
    moveq #13,%d7
#endif
1:
    moveq #19,%d6
2:
    expand_row 0,PAIRED_ROWS
    expand_row 8,PAIRED_ROWS
    expand_row 16,PAIRED_ROWS
    expand_row 24,PAIRED_ROWS
    expand_row 1280,PAIRED_ROWS
    expand_row 1288,PAIRED_ROWS
    expand_row 1296,PAIRED_ROWS
    expand_row 1304,PAIRED_ROWS
    adda.w #64,%a0
    dbra %d6,2b
    adda.w #1280,%a0
    dbra %d7,1b
    movem.l (%sp)+,%d6-%d7/%a2
    rts
    .section .note.GNU-stack,"",@progbits
