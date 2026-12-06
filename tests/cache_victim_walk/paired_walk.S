    .set noreorder
    .set noat
    .text

    /* Keep the original four LW slots, stores, checksum and loop branch.
       Only the load base registers differ between the two templates. */
    .macro step w1, w2, next, target
    and     $t2, $s0, $s2
    and     $t3, $s0, $s4
    addu    $t2, $t2, $s3
    addu    $t3, $t3, $s5
    sw      $t6, 8($t2)
    lw      $t1, 0(\w1)
    lw      $s0, 0(\w2)
    lw      $t5, 4(\w2)
    sw      $t6, 8($t3)
    lw      $t0, 0(\next)
    addu    $s7, $s7, $t5
    addiu   $t6, $t6, -1
    bne     $t6, $zero, \target
     nop
    .endm

    /* All branches are PC-relative so each template can run at the
       same aligned address after publishing and invalidating it. */
    .macro routine name, independent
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

    lw      $a0, 108($a0)
    lw      $t0, 0($s0)
    addiu   $t6, $zero, 512
    move    $s7, $zero
    mfc0    $t7, $9
2:
    .if \independent
    step $a1, $a2, $a3, 3f
3:
    step $v0, $v1, $t4, 4f
4:
    step $t8, $t9, $s1, 5f
5:
    step $s6, $fp, $a0, 2b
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
