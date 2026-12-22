    .text
    .global __mulsi3, __divsi3, __udivsi3, __modsi3, __umodsi3
__mulsi3:
    move.w  4(%sp), %d0         | a_hi
    mulu.w  10(%sp), %d0        | a_hi * b_lo
    move.w  6(%sp), %d1         | a_lo
    mulu.w  8(%sp), %d1         | a_lo * b_hi
    add.w   %d1, %d0
    swap    %d0
    clr.w   %d0
    move.w  6(%sp), %d1         | a_lo
    mulu.w  10(%sp), %d1        | a_lo * b_lo
    add.l   %d1, %d0
    rts

| int32_t __divsi3(int32_t a, int32_t b) — знаковое 32-битное деление для Motorola 68000
__divsi3:
    movem.l %d2-%d4, -(%sp)
    move.l  16(%sp), %d0        | dividend (a)
    move.l  20(%sp), %d1        | divisor (b)
    beq.s   .div_zero

    moveq   #0, %d4             | sign flag
    tst.l   %d0
    bpl.s   .a_pos
    neg.l   %d0
    not.b   %d4
.a_pos:
    tst.l   %d1
    bpl.s   .b_pos
    neg.l   %d1
    not.b   %d4
.b_pos:
    cmpi.l  #0xFFFF, %d1
    bhi.s   .slow_div
    move.l  %d0, %d2
    swap    %d2
    cmp.w   %d1, %d2
    bcc.s   .slow_div
    divu.w  %d1, %d0
    andi.l  #0xFFFF, %d0
    bra.s   .apply_sign

.slow_div:
    move.l %d1,-(%sp)
    move.l %d0,-(%sp)
    jsr __udivsi3
    addq.l #8,%sp

.apply_sign:
    tst.b   %d4
    beq.s   .div_ret
    neg.l   %d0
.div_ret:
    movem.l (%sp)+, %d2-%d4
    rts
.div_zero:
    moveq   #0, %d0
    movem.l (%sp)+, %d2-%d4
    rts

| Unsigned division, common small-divisor path uses two native divides.
__udivsi3:
    move.l %d2,-(%sp)
    move.l 8(%sp),%d0
    move.l 12(%sp),%d1
    cmpi.l #65536,%d1
    bcc.s .unsigned_slow
    move.l %d0,%d2
    clr.w %d2
    swap %d2
    divu.w %d1,%d2
    move.w %d2,%d0
    swap %d0
    move.w 10(%sp),%d2
    divu.w %d1,%d2
    move.w %d2,%d0
    move.l (%sp)+,%d2
    rts
.unsigned_slow:
    | Normalize to a word divisor, then correct the approximate quotient.
    move.l %d1,%d2
.normalize:
    lsr.l #1,%d1
    lsr.l #1,%d0
    cmpi.l #65536,%d1
    bcc.s .normalize
    divu.w %d1,%d0
    andi.l #65535,%d0
    move.l %d2,%d1
    mulu.w %d0,%d1
    swap %d2
    mulu.w %d0,%d2
    swap %d2
    tst.w %d2
    bne.s .correct
    add.l %d2,%d1
    bcs.s .correct
    cmp.l 8(%sp),%d1
    bls.s .unsigned_return
.correct:
    subq.l #1,%d0
.unsigned_return:
    move.l (%sp)+,%d2
    rts
__modsi3:
    move.l 8(%sp),-(%sp)
    move.l 8(%sp),-(%sp)
    jsr __divsi3
    addq.l #8,%sp
    bra.s .remainder
__umodsi3:
    move.l 8(%sp),-(%sp)
    move.l 8(%sp),-(%sp)
    jsr __udivsi3
    addq.l #8,%sp
.remainder:
    move.l 8(%sp),-(%sp)
    move.l %d0,-(%sp)
    jsr __mulsi3
    addq.l #8,%sp
    move.l 4(%sp),%d1
    sub.l %d0,%d1
    move.l %d1,%d0
    rts
    .section .note.GNU-stack,"",@progbits
