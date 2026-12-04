/* A 64-line read-only sweep. Timed code and priming are shared across the
 * four address layouts and both cache states. No table or stack loads
 * can touch D-cache between preparation and the measured stream. */
    .set noreorder
    .section .text.accu_refill_page,"ax",@progbits

    .macro page name, fp
    .balign 32
    .global \name
    .ent \name
\name:
    move     $t0,$a0
    li       $t5,64
1:  cache    0x15,0($t0)       /* Hit writeback-invalidate D. */
    addiu    $t5,$t5,-1
    bnez     $t5,1b
     addiu   $t0,$t0,16
    sync
    andi     $t0,$a1,0x100
    beqz     $t0,3f
     move    $t0,$a0
    li       $t5,64
2:  lw       $t1,0($t0)
    addiu    $t5,$t5,-1
    bnez     $t5,2b
     addiu   $t0,$t0,16
3:  andi     $t0,$a1,0x200
    beqz     $t0,5f
     lui     $t0,0xa440
    lw       $t1,0x10($t0)
    andi     $t1,$t1,0x3fe
    li       $t5,4096
4:  lw       $t6,0x10($t0)
    andi     $t6,$t6,0x3fe
    bne      $t6,$t1,5f
     addiu   $t5,$t5,-1
    bnez     $t5,4b
     nop
    sw       $zero,0($t0)
    sync
    li       $t0,1             /* VI line timeout. Elapsed is absent. */
    jr       $ra
     sw      $t0,16($a3)
5:  sw       $zero,0($t0)      /* Stop VI after alignment, or reaffirm off. */
    sync
    la       $t0,.Lstart\@
    la       $t1,.Lreturn\@
6:  cache    0x14,0($t0)       /* Warm I after all D-cache and VI setup. */
    addiu    $t0,$t0,32
    sltu     $t6,$t1,$t0
    beqz     $t6,6b
     nop
    lw       $t8,0($a2)        /* Common uncached prime in a third page. */
    lw       $t8,4($a2)
    andi     $a1,$a1,1
    li       $t7,6
    subu     $t7,$t7,$a1
    move     $t3,$zero
    li       $t2,0x811c9dc5
    li       $t5,64
    b        .Lstart\@
     nop
    .balign 32
.Lstart\@:
    mfc0     $v0,$9
    nop
    nop
    nop
7:  srlv     $t0,$t3,$a1
    sllv     $t1,$t3,$t7
    or       $t0,$t0,$t1
    andi     $t0,$t0,63
    sll      $t0,$t0,4
    addu     $t0,$t0,$a0
    .if \fp
    lwc1     $f8,0($t0)
    .else
    lw       $t1,0($t0)
    .endif
    addiu    $t3,$t3,1
    addiu    $t5,$t5,-1
    sll      $t4,$t2,5
    addu     $t2,$t4,$t2
    nop
    nop
    .if \fp
    mfc1     $t1,$f8
    .else
    nop
    .endif
    nop
    nop
    bnez     $t5,7b
     xor     $t2,$t2,$t1
    sync
    mfc0     $v1,$9
    nop
    nop
    subu     $v1,$v1,$v0
    sw       $t2,4($a3)
    sw       $t1,8($a3)
    sw       $t8,12($a3)
.Lreturn\@:
    jr       $ra
     sw      $v1,0($a3)
    .end \name
    .endm

    page accu_page_lw,0
    page accu_page_lwc1,1
