    .set noreorder
    .text
    .balign 32
    .globl cache_conflict_probe
    .ent cache_conflict_probe
cache_conflict_probe:
    /* No stack or unrelated KSEG0 accesses between the SH and either DMA.
       a0/a1 are the cached/backing source, a2 is the load address, a3 is
       the uncached record. */
    move    $t9,$ra
    lw      $t0,0($a0)
    sw      $t0,0($a3)
    ori     $t2,$zero,0x6a1d
    mfc0    $t0,$9
    sh      $t2,2($a0)
    sync
    mfc0    $t1,$9
    lw      $t2,0($a1)
    lw      $t3,0($a0)
    sw      $t0,4($a3)
    sw      $t1,8($a3)
    sw      $t2,12($a3)
    sw      $t3,16($a3)
    jal     .Lsample_dma
     addiu  $t8,$a3,36
    beqz    $v0,.Lreturn
     nop

    mfc0    $t0,$9
    lw      $t2,0($a2)
    or      $t2,$t2,$zero
    sync
    mfc0    $t1,$9
    lw      $t3,0($a1)
    sw      $t0,20($a3)
    sw      $t1,24($a3)
    sw      $t2,28($a3)
    sw      $t3,32($a3)
    jal     .Lsample_dma
     addiu  $t8,$a3,116
.Lreturn:
    jr      $t9
     nop
    .end cache_conflict_probe

.Lsample_dma:
    lui     $t0,0xa404
    lui     $t1,0xa408
    lui     $t2,0xa400
    lui     $t3,0xa430
    sw      $zero,0x6c0($t2)
    sw      $zero,0x6c4($t2)
    sw      $zero,0x6c8($t2)
    sw      $zero,0x6cc($t2)
    sw      $zero,0($t1)
    ori     $t6,$zero,0x12d         /* Release and enable interrupt on BREAK. */
    mfc0    $t4,$9
    sw      $t6,16($t0)
    sync
    mfc0    $t5,$9
    sw      $t4,0($t8)
    sw      $t5,4($t8)
    lui     $v0,1
1:
    mfc0    $t5,$9
    lw      $t6,8($t3)
    andi    $t7,$t6,1
    bnez    $t7,2f
     addiu  $v0,$v0,-1
    bnez    $v0,1b
     move   $t4,$t5
    jr      $ra
     nop
2:
    mfc0    $t5,$9
    sw      $t4,8($t8)
    sw      $t5,12($t8)

    mfc0    $t4,$9
    sw      $t6,24($t8)
    lw      $t5,16($t0)
    sw      $t5,28($t8)
    lw      $t5,0($t0)
    sw      $t5,32($t8)
    lw      $t5,4($t0)
    sw      $t5,36($t8)
    lw      $t5,8($t0)
    sw      $t5,40($t8)
    lw      $t5,0($t1)
    sw      $t5,44($t8)
    lw      $t5,0($a1)
    sw      $t5,48($t8)
    lw      $t5,0x6c0($t2)
    sw      $t5,52($t8)
    lw      $t5,0x6c4($t2)
    sw      $t5,56($t8)
    lw      $t5,0x6c8($t2)
    sw      $t5,60($t8)
    lw      $t5,0x6cc($t2)
    sw      $t5,64($t8)
    mfc0    $t5,$9
    sw      $t4,16($t8)
    sw      $t5,20($t8)

    ori     $t6,$zero,8             /* Clear MI.SP after the CPU snapshot. */
    mfc0    $t4,$9
    sw      $t6,16($t0)
    sync
    lw      $t7,8($t3)
    mfc0    $t5,$9
    sw      $t4,68($t8)
    sw      $t5,72($t8)
    sw      $t7,76($t8)
    jr      $ra
     ori    $v0,$zero,1

    .section .rodata.rsp_cache_conflict,"a",@progbits
    .balign 8
    .globl dma_program, dma_program_end
dma_program:
    ori     $8,$0,0x6c0
    mtc0    $8,$0
    lw      $8,0($0)
    mtc0    $8,$1
    ori     $8,$0,15
    mtc0    $8,$2
1:
    mfc0    $8,$6
    bnez    $8,1b
     nop
    break   0
dma_program_end:
