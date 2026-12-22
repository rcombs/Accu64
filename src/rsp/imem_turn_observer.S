#include "imem_turn.h"

    .section .text.accu64.after_scopes.final.52.imem_turn_observer,"ax",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl accu_imem_turn_clock, accu_imem_turn_clock_end
    .globl accu_imem_turn_release, accu_imem_turn_dram_tap, accu_imem_turn_cause_tap
/* a0 is the initialized clock record and a1 is the installed entry.
 * Only registers are live from clearing HALT to the common handoff. */
accu_imem_turn_clock:
    .irp off,0,32,64,96,128,160,192,224,256,288,320,352,384,416,448,480
    cache   0x14,\off($a1)
    .endr
    lw      $a2,0($a0)
    lw      $a3,4($a0)
    lui     $t0,0xa440
    lui     $t1,0xa404
    lui     $t2,0xa470
    mfc0    $t5,$9
    li      $v0,1875000
1:  mfc0    $t3,$9
    lw      $t8,0x10($t0)
    mfc0    $t4,$9
    andi    $t9,$t8,0x3fe
    li      $t6,190
    beq     $t9,$t6,2f
     subu   $t9,$t4,$t5
    sltu    $t9,$t9,$v0
    bnez    $t9,1b
     nop
    jr      $ra
     nop
2:  mfc0    $t3,$9
    lw      $t8,0x10($t0)
    mfc0    $t4,$9
    andi    $t9,$t8,0x3fe
    li      $t6,192
    beq     $t9,$t6,3f
     subu   $t9,$t4,$t5
    sltu    $t9,$t9,$v0
    bnez    $t9,2b
     nop
    jr      $ra
     nop
3:  lw      $t5,0x10($t2)        /* RI before the DMA. */
    sw      $zero,0($t0)        /* Stop the vertically empty VI. */
    sync
    lw      $t9,0($t0)
    bnez    $t9,9f
     li     $t9,0xaad           /* Clear HALT/BROKE/step/IRQ, SIG0/1 and INTR_BREAK. */
    mfc0    $v0,$9
accu_imem_turn_release:
    sw      $t9,0x10($t1)
    sync
    mfc0    $v1,$9
    move    $t2,$zero
    move    $t6,$zero
    beqz    $a2,7f
     move   $t7,$zero
    li      $t9,IT_CAUSE
    bne     $a2,$t9,5f
     nop

    .balign 32
4:  mfc0    $t2,$9
accu_imem_turn_cause_tap:
    mfc0    $t6,$13
    nop
    nop
    andi    $t9,$t6,0x400
    bnez    $t9,6f
     nop
    subu    $t9,$t2,$v0
    sltu    $t9,$t9,$a3
    bnez    $t9,4b
     move   $t7,$t2          /* Previous sample opening, even on timeout. */
    b       7f
     nop

5:  mfc0    $t2,$9
    nop
    nop
    subu    $t9,$t2,$v0
    sltu    $t9,$t9,$a3
    bnez    $t9,5b
     nop

    .balign 32
    mfc0    $t7,$9
accu_imem_turn_dram_tap:
    lw      $t6,4($t1)
    or      $t6,$t6,$zero
6:  mfc0    $t2,$9
7:  li      $a3,IT_HANDOFF
8:  mfc0    $a2,$9
    nop
    nop
    subu    $t9,$a2,$v0
    sltu    $t9,$t9,$a3
    bnez    $t9,8b
     nop
    sw      $t3,8($a0)
    sw      $t4,12($a0)
    sw      $t8,16($a0)
    sw      $t5,20($a0)
    sw      $v0,24($a0)
    sw      $v1,28($a0)
    sw      $t7,32($a0)
    sw      $t2,36($a0)
    sw      $t6,40($a0)
    sw      $a2,44($a0)
9:  jr      $ra
     nop
    .balign 32
accu_imem_turn_clock_end:
    .set pop
