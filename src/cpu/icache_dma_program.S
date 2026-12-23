    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_icache_dma_code, accu_icache_dma_end

/* Run through KSEG1 so the worker cannot replace the warmed target line.
   a0 is the cached target, a1 the test arm, a2 the two result words,
   and a3 the SP DMEM source offset. The target clobbers only v0 and ra. */
accu_icache_dma_code:
    move    $t9,$ra
    jalr    $a0
     nop
    sw      $v0,0($a2)
    addiu   $t0,$zero,42
    bne     $v0,$t0,.Lreturn
     addiu  $v0,$zero,1

    lui     $t0,0xa404
    lui     $t1,0x1fff
    ori     $t1,$t1,0xffff
    and     $t1,$t1,$a0
    sw      $a3,0($t0)
    sw      $t1,4($t0)
    addiu   $t1,$zero,7
    sw      $t1,12($t0)
    sync

    ori     $t1,$zero,32768
.Ldma:
    lw      $t2,20($t0)
    lw      $t3,24($t0)
    or      $t2,$t2,$t3
    beqz    $t2,.Lready
     addiu  $t1,$t1,-1
    bnez    $t1,.Ldma
     nop
    b       .Lreturn
     move   $v0,$zero

.Lready:
    /* The alias selects a different physical tag at the same index. */
    lui     $t0,0x4
    xor     $t1,$a0,$t0
    beqz    $a1,.Lwrong_index
     addiu  $t0,$zero,1
    beq     $a1,$t0,.Lhit
     addiu  $t0,$zero,2
    beq     $a1,$t0,.Lindex
     nop
    b       .Lhit
     move   $t1,$a0
.Lwrong_index:
    xori    $t1,$t1,32
.Lhit:
    cache   0x10,0($t1)
    b       .Lsample
     nop
.Lindex:
    cache   0,0($t1)
.Lsample:
    jalr    $a0
     nop
    sw      $v0,4($a2)
    addiu   $v0,$zero,1
.Lreturn:
    jr      $t9
     nop
accu_icache_dma_end:
    .if accu_icache_dma_end - accu_icache_dma_code > 0x400
    .error "I-cache DMA worker exceeds semantic code scratch"
    .endif
    .set pop
