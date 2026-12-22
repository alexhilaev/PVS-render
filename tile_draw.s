    .text
    .global tile_flat, tile_texture
| ABI: all arguments occupy four stack bytes. d0/d1/a0/a1 are volatile.
| tile_flat(dst, count, starting_row, duplicated_color)
tile_flat:
    move.l %d2,-(%sp)
    move.l 8(%sp),%a0
    move.l 12(%sp),%d1
    move.l 16(%sp),%d2
    move.l 20(%sp),%d0
    tst.w %d2
    beq.s .flat_blocks
.flat_head:
    move.b %d0,(%a0)
    subq.w #1,%d1
    beq.s .flat_done
    addq.w #1,%d2
    cmpi.w #8,%d2
    beq.s .flat_boundary
    addq.l #4,%a0
    bra.s .flat_head
.flat_boundary:
    adda.w #612,%a0
.flat_blocks:
    cmpi.w #8,%d1
    blo.s .flat_tail
    move.b %d0,(%a0)
    move.b %d0,4(%a0)
    move.b %d0,8(%a0)
    move.b %d0,12(%a0)
    move.b %d0,16(%a0)
    move.b %d0,20(%a0)
    move.b %d0,24(%a0)
    move.b %d0,28(%a0)
    subq.w #8,%d1
    beq.s .flat_done
    adda.w #640,%a0
    bra.s .flat_blocks
.flat_tail:
    move.b %d0,(%a0)
    subq.w #1,%d1
    beq.s .flat_done
    addq.l #4,%a0
    bra.s .flat_tail
.flat_done:
    move.l (%sp)+,%d2
    rts

.global tile_flat_pair
| Same span, two adjacent sample bytes per word; destination must be even.
tile_flat_pair:
    move.l %d2,-(%sp)
    move.l 8(%sp),%a0
    move.l 12(%sp),%d1
    move.l 16(%sp),%d2
    move.l 20(%sp),%d0
    tst.w %d2
    beq.s .pair_blocks
.pair_head:
    move.w %d0,(%a0)
    subq.w #1,%d1
    beq.s .pair_done
    addq.w #1,%d2
    cmpi.w #8,%d2
    beq.s .pair_boundary
    addq.l #4,%a0
    bra.s .pair_head
.pair_boundary:
    adda.w #612,%a0
.pair_blocks:
    cmpi.w #8,%d1
    blo.s .pair_tail
    move.w %d0,(%a0)
    move.w %d0,4(%a0)
    move.w %d0,8(%a0)
    move.w %d0,12(%a0)
    move.w %d0,16(%a0)
    move.w %d0,20(%a0)
    move.w %d0,24(%a0)
    move.w %d0,28(%a0)
    subq.w #8,%d1
    beq.s .pair_done
    adda.w #640,%a0
    bra.s .pair_blocks
.pair_tail:
    move.w %d0,(%a0)
    subq.w #1,%d1
    beq.s .pair_done
    addq.l #4,%a0
    bra.s .pair_tail
.pair_done:
    move.l (%sp)+,%d2
    rts

| tile_texture(dst, column_src, count, starting_row, Q16_phase, Q16_step)
| Caller uses this path only when all sampled original Q8 coordinates >= 0.
    .macro sample displacement
    move.l %d0,%d1
    swap %d1
    andi.w #31,%d1
    move.b (%a1,%d1.w),\displacement(%a0)
    sub.l %d2,%d0
    .endm
tile_texture:
    movem.l %d2-%d4,-(%sp)
    move.l 16(%sp),%a0
    move.l 20(%sp),%a1
    move.l 24(%sp),%d3
    move.l 28(%sp),%d4
    move.l 32(%sp),%d0
    move.l 36(%sp),%d2
    tst.w %d4
    beq.s .texture_blocks
.texture_head:
    sample 0
    subq.w #1,%d3
    beq.w .texture_done
    addq.w #1,%d4
    cmpi.w #8,%d4
    beq.s .texture_boundary
    addq.l #4,%a0
    bra.s .texture_head
.texture_boundary:
    adda.w #612,%a0
.texture_blocks:
    cmpi.w #8,%d3
    blo.w .texture_tail
    sample 0
    sample 4
    sample 8
    sample 12
    sample 16
    sample 20
    sample 24
    sample 28
    subq.w #8,%d3
    beq.s .texture_done
    adda.w #640,%a0
    bra.w .texture_blocks
.texture_tail:
    sample 0
    subq.w #1,%d3
    beq.s .texture_done
    addq.l #4,%a0
    bra.s .texture_tail
.texture_done:
    movem.l (%sp)+,%d2-%d4
    rts
    .section .note.GNU-stack,"",@progbits
