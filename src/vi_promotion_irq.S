    .set noreorder
    .set noat
    .section .text.accu_vi_promotion_irq_entry,"ax",@progbits
    .align 4
    .globl accu_vi_promotion_irq_entry
    .ent accu_vi_promotion_irq_entry
accu_vi_promotion_irq_entry:
    mfc0    $k0, $13
    nop
    nop
    andi    $k1, $k0, 0x7c
    bnez    $k1, 1f
     andi   $k1, $k0, 0x400
    beqz    $k1, 1f
     nop
    lui     $k1, %hi(accu_vi_promotion_irq_log)
    lw      $k1, %lo(accu_vi_promotion_irq_log)($k1)
    beqz    $k1, 1f
     nop
    lw      $k0, 20($k1)
    bnez    $k0, 2f
     nop
    mfc0    $k0, $9
    nop
    nop
    sw      $k0, 0($k1)
    mfc0    $k0, $13
    nop
    nop
    sw      $k0, 12($k1)
    mfc0    $k0, $14
    nop
    nop
    sw      $k0, 16($k1)
    lui     $k0, 0xa430
    lw      $k0, 8($k0)
    sw      $k0, 4($k1)
    lui     $k0, 0xa440
    lw      $k0, 16($k0)
    sw      $k0, 8($k1)
    b       3f
     ori    $k0, $zero, 1
2:
    addiu   $k0, $k0, 1
3:
    sw      $k0, 20($k1)
    /* Return with CPU delivery disabled while preserving raw MI and its mask. */
    mfc0    $k0, $12
    addiu   $k1, $zero, -2
    nop
    and     $k0, $k0, $k1
    mtc0    $k0, $12
    nop
    nop
    nop
    eret
     nop
1:
    j       inthandler
     nop
    .end accu_vi_promotion_irq_entry
