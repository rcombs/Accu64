#include "joybus_short_reply_layout.h"

    .set noreorder
    .set noat
    .section .rodata.joybus_short_reply,"a",@progbits
    .balign 32
    .globl jsr_image
/* a0: report row, a1: SI DMA register byte offset, a2: physical buffer. */
jsr_image:
    li      $t0,JSR_CODE
    addiu   $t1,$t0,JSR_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    lui     $t0,0xa480
    lui     $t1,0xa430
    addu    $t2,$t0,$a1
    li      $t3,0x1fc007c0
    li      $v1,JSR_WINDOW
    sw      $a2,0($t0)
    sync
    move    $a1,$zero              /* Last BUSY observation. */
    move    $a2,$zero              /* First idle observation. */
    move    $a3,$zero              /* Last IRQ-negative observation. */
    mfc0    $t4,$9
    sw      $t3,0($t2)
    sync
    mfc0    $t5,$9
    move    $t2,$zero              /* First IRQ-positive observation. */
    nop
    subu    $t5,$t5,$t4

.Lsample:
    mfc0    $t6,$9
    lw      $t8,24($t0)
    lw      $t9,8($t1)
    mfc0    $t7,$9
    subu    $t6,$t6,$t4
    andi    $t3,$t8,3
    andi    $v0,$t9,2
    subu    $t7,$t7,$t4
    bnez    $a2,.Lsample_irq
     nop
    beqz    $t3,.Lidle
     nop
    b       .Lsample_irq
     move   $a1,$t6
.Lidle:
    move    $a2,$t7
.Lsample_irq:
    bnez    $t2,.Lcheck
     nop
    beqz    $v0,.Lno_irq
     nop
    b       .Lcheck
     move   $t2,$t7
.Lno_irq:
    move    $a3,$t6
.Lcheck:
    bnez    $t3,.Ldeadline
     nop
    bnez    $v0,.Ldone
     nop
.Ldeadline:
    sltu    $v0,$t7,$v1
    bnez    $v0,.Lsample
     nop
    move    $t8,$zero
    move    $t9,$zero
.Ldone:
    sw      $t5,JSR_ISSUE_HI($a0)
    sw      $a1,JSR_BUSY_LO($a0)
    sw      $a2,JSR_BUSY_HI($a0)
    sw      $a3,JSR_IRQ_LO($a0)
    sw      $t2,JSR_IRQ_HI($a0)
    sw      $t8,JSR_FINAL_STATUS($a0)
    jr      $ra
     sw     $t9,JSR_FINAL_MI($a0)
    .org jsr_image + JSR_CODE_BYTES
