/* Relocatable image. The guest patches only the labeled instructions. */
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.33.cop1_mixed,"a",@progbits
    .balign 32
    .globl accu_mix_image, accu_mix_end, accu_mix_count
    .globl accu_mix_load, accu_mix_slots, accu_mix_mul, accu_mix_store
accu_mix_image:
    move    $t0,$a3
    addiu   $t1,$a3,accu_mix_end-accu_mix_image
1:  cache   0x14,0($t0)          /* Warm the image before preparing the D-cache. */
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    move    $t4,$a0
    li      $t5,128
2:  cache   0x01,0($t4)
    addiu   $t5,$t5,-1
    bnez    $t5,2b
     addiu  $t4,$t4,16
    move    $t4,$a0
    andi    $t6,$a1,0xff
    li      $t5,128
    li      $t0,1
    beq     $t6,$t0,3f
     li     $t0,3
    addiu   $t4,$t4,0x2000
3:  lw      $t7,0($t4)
    bne     $t6,$t0,4f
     xori   $t7,$t7,0xffff
    sw      $t7,0($t4)
4:  addiu   $t5,$t5,-1
    bnez    $t5,3b
     addiu  $t4,$t4,16

    ctc1    $zero,$31
    lui     $t0,0xdead
    mtc1    $t0,$f0
    lui     $t3,0x3fc0
    mtc1    $t3,$f12
    lui     $t1,0x4030
    mtc1    $t1,$f14
    lui     $t4,0x3f40
    mtc1    $t4,$f8
    lui     $t4,0xc000
    mtc1    $t4,$f10
    addiu   $a3,$a0,1024
    li      $t6,64
    sync

    andi    $t4,$a1,0x100
    move    $v0,$zero
    move    $v1,$zero
    beqz    $t4,8f
     move   $a1,$zero
    lui     $t4,0xa440
    li      $t5,192
    mfc0    $t2,$9
    lui     $t7,0x0040
    move    $t9,$zero
5:  mfc0    $v0,$9
    lw      $a1,16($t4)
    andi    $a1,$a1,0x3fe
    mfc0    $v1,$9
    bne     $a1,$t5,6f
     subu   $t8,$v1,$t2
    bnez    $t9,8f              /* Require a negative observation first. */
     move   $v0,$t9
6:  move    $t9,$v0             /* Keep last-negative opening for the edge bracket. */
    sltu    $t8,$t8,$t7
    bnez    $t8,5b
     nop
    jr      $ra
     li     $v0,1

    .balign 32
8:
accu_mix_count:
    mfc0    $t8,$9
    nop
    nop
    nop
9:
accu_mix_load:
    lw      $t0,0($a0)
accu_mix_slots:
    mtc1    $t0,$f2
    add.s   $f4,$f2,$f8
    addiu   $a0,$a0,16
accu_mix_mul:
    mul.s   $f6,$f2,$f10
accu_mix_store:
    sw      $t1,0($a3)
    addiu   $t6,$t6,-1
    bnez    $t6,9b
     addiu  $a3,$a3,16
    mfc0    $t7,$9
    sync
    mfc0    $t9,$9
    mfc1    $t1,$f0
    mfc1    $t2,$f4
    mfc1    $t3,$f6
    cfc1    $t4,$31
    sw      $v0,0($a2)
    sw      $v1,4($a2)
    sw      $a1,8($a2)
    sw      $t8,12($a2)
    sw      $t7,16($a2)
    sw      $t9,20($a2)
    sw      $t0,24($a2)
    sw      $t1,28($a2)
    sw      $t2,32($a2)
    sw      $t3,36($a2)
    sw      $t4,40($a2)
    jr      $ra
     move   $v0,$zero
    .balign 32
accu_mix_end:
