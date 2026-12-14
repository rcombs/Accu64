    .section .text.accu64.after_scopes.final.51.imem_write_aperture_image,"ax",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl accu_imem_write_aperture, accu_imem_write_aperture_end
    .globl accu_imem_write_aperture_tap, accu_imem_write_aperture_poll
/* a0 points to the scratch plan and register results; a1 is the installed
 * entry. No RDRAM accesses occur between loading the plan and returning
 * the one-shot result except the selected load itself. */
accu_imem_write_aperture:
    .irp offset,0,32,64,96,128,160,192,224,256
    cache   0x14,\offset($a1)
    .endr
    lw      $t0,0($a0)       /* selected word or register */
    lw      $t1,4($a0)       /* delay from the anchor */
    lw      $t2,8($a0)       /* final primary row base, or zero for idle */
    lw      $t3,12($a0)      /* primary end */
    lw      $v1,16($a0)      /* queued release stamp */
    lw      $t9,20($a0)      /* stop polling at this elapsed Count */
    lui     $a2,0xa404
    bnez    $t2,1f
     move   $t7,$zero

    /* Idle control issues the same WLEN from the resident RSP. */
    ori     $t5,$zero,1
    mfc0    $v1,$9
    sw      $t5,0x10($a2)
    sync
    mfc0    $t5,$9
    move    $t4,$v1
    move    $t6,$zero
    b       3f
     move   $a3,$v1

    .balign 32
1:  mfc0    $t4,$9
accu_imem_write_aperture_poll:
    lw      $t6,4($a2)
    mfc0    $t5,$9
    sltu    $v0,$t6,$t2
    sltu    $a1,$t6,$t3
    bnez    $v0,2f
     subu   $v0,$t5,$v1
    bnez    $a1,3f
     move   $a3,$t5
2:  sltu    $v0,$v0,$t9
    bnez    $v0,1b
     move   $t7,$t6
    move    $a3,$t5
3:  mfc0    $t8,$9
    subu    $t8,$t8,$a3
    sltu    $t8,$t8,$t1
    bnez    $t8,3b
     nop

    .balign 32
    mfc0    $t8,$9
accu_imem_write_aperture_tap:
    lw      $t9,0($t0)
    or      $t9,$t9,$zero
    mfc0    $v0,$9
    sw      $v1,24($a0)
    sw      $t4,28($a0)
    sw      $t6,32($a0)
    sw      $t5,36($a0)
    sw      $t7,40($a0)
    sw      $t8,44($a0)
    sw      $t9,48($a0)
    jr      $ra
     sw     $v0,52($a0)
    .balign 32
accu_imem_write_aperture_end:
    .set pop
