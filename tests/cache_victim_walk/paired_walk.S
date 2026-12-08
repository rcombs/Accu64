    .set noreorder
    .set noat
    .text

    /* Keep the original four LW slots, stores, checksum and loop branch.
       Only the load base registers differ between the two templates. */
    .macro step w1, w2, next, target, limit=$zero, opening=0, cut=0
    and     $t2, $s0, $s2
    and     $t3, $s0, $s4
    addu    $t2, $t2, $s3
    addu    $t3, $t3, $s5
    sw      $t6, 8($t2)
    .if \cut
        .if \cut == 1
        mfc0    $k1, $9
        .else
        nop
        .endif
    .endif
    lw      $t1, 0(\w1)
    .if \cut
        or      $t1, $t1, $zero
        .if \cut == 2
        mfc0    $k1, $9
        .else
        nop
        .endif
    .endif
    lw      $s0, 0(\w2)
    .if \cut
        or      $s0, $s0, $zero
        .if \cut == 3
        mfc0    $k1, $9
        .else
        nop
        .endif
    .endif
    lw      $t5, 4(\w2)
    sw      $t6, 8($t3)
    .if \opening
    mfc0    $k0, $9
    .endif
    lw      $t0, 0(\next)
    addu    $s7, $s7, $t5
    addiu   $t6, $t6, -1
    bne     $t6, \limit, \target
     nop
    .endm

    /* All branches are PC-relative so each template can run at the
       same aligned address after publishing and invalidating it. */
    .macro routine name, independent, window=0
    .balign 32
    .globl \name, \name\()_end
    .ent \name
\name:
    addiu   $sp, $sp, -96
    sd      $s0, 0($sp)
    sd      $s1, 8($sp)
    sd      $s2, 16($sp)
    sd      $s3, 24($sp)
    sd      $s4, 32($sp)
    sd      $s5, 40($sp)
    sd      $s6, 48($sp)
    sd      $s7, 56($sp)
    sd      $fp, 64($sp)
    sw      $a0, 72($sp)
    sw      $a1, 76($sp)

    lw      $s0, 0($a0)
    lw      $s2, 8($a0)
    lw      $s3, 12($a0)
    lw      $s4, 16($a0)
    lw      $s5, 20($a0)

    /* Each triple contains both walker bases and the next primary.
       The control also preloads all twelve addresses. */
    lw      $a1, 64($a0)
    lw      $a2, 68($a0)
    lw      $a3, 72($a0)
    lw      $v0, 76($a0)
    lw      $v1, 80($a0)
    lw      $t4, 84($a0)
    lw      $t8, 88($a0)
    lw      $t9, 92($a0)
    lw      $s1, 96($a0)
    lw      $s6, 100($a0)
    lw      $fp, 104($a0)

    addiu   $t2, $a0, 24
    addiu   $t3, $a0, 64
1:
    lw      $t0, 0($t2)
    lw      $t1, 0($t0)
    addiu   $t2, $t2, 4
    bne     $t2, $t3, 1b
     nop

#ifdef ACCU64_WALK_PHASE
    lw      $k1, 112($a0)
    .if \window
    lw      $k0, 116($a0)
    .endif
#endif
    lw      $a0, 108($a0)
    lw      $t0, 0($s0)
    addiu   $t6, $zero, 512
    move    $s7, $zero
#ifdef ACCU64_WALK_PHASE
    /* Prime code and data before waiting. The measured loop starts
       immediately after the register-only phase gate. */
11:
    mfc0    $t2, $9
    subu    $t2, $t2, $k1
    bltz    $t2, 11b
     nop
#else
    .if \window
    addiu   $k0, $zero, 508
    .endif
#endif
    mfc0    $t7, $9
2:
    .if \independent
    step $a1, $a2, $a3, 3f
3:
    step $v0, $v1, $t4, 4f
4:
    step $t8, $t9, $s1, 5f
5:
    .if \window
    step $s6, $fp, $a0, 2b, $k0
    beq     $t6, $zero, 9f
     nop
    /* The second group records one aperture. Return to the ordinary
       loop with the same remaining count and original loop terminator. */
    step $a1, $a2, $a3, 6f, $zero, 1
6:
    step $v0, $v1, $t4, 7f, $zero, 0, \window
7:
    step $t8, $t9, $s1, 8f
8:
    step $s6, $fp, $a0, 10f
10:
    sw      $k0, 80($sp)
    sw      $k1, 84($sp)
    b       2b
     move   $k0, $zero
9:
    .else
    step $s6, $fp, $a0, 2b
    .endif
    .else
    step $t0, $t1, $s0, 3f
3:
    step $t0, $t1, $s0, 4f
4:
    step $t0, $t1, $s0, 5f
5:
    step $t0, $t1, $s0, 2b
    .endif
    mfc0    $t8, $9

    lw      $a0, 72($sp)
    lw      $a1, 76($sp)
    lw      $v0, 0($a0)
    lw      $s1, 4($a0)
    lui     $v1, 0x2000
    or      $v0, $v0, $v1
    or      $s1, $s1, $v1
    lw      $t2, 8($v0)
    lw      $t3, 8($s1)
    sw      $t7, 0($a1)
    sw      $t8, 4($a1)
    sw      $s7, 8($a1)
    sw      $s0, 12($a1)
    sw      $t2, 16($a1)
    sw      $t3, 20($a1)
    .if \window
    lw      $t2, 80($sp)
    lw      $t3, 84($sp)
    sw      $t2, 24($a1)
    sw      $t3, 28($a1)
    .endif

    ld      $s0, 0($sp)
    ld      $s1, 8($sp)
    ld      $s2, 16($sp)
    ld      $s3, 24($sp)
    ld      $s4, 32($sp)
    ld      $s5, 40($sp)
    ld      $s6, 48($sp)
    ld      $s7, 56($sp)
    ld      $fp, 64($sp)
    jr      $ra
     addiu  $sp, $sp, 96
\name\()_end:
    .end \name
    .endm

    routine paired_dependent, 0
    routine paired_preloaded, 1

#ifdef ACCU64_WALK_WINDOW
    routine window_first_demand, 1, 1
    routine window_second_demand, 1, 2
    routine window_second_return, 1, 3
#endif
