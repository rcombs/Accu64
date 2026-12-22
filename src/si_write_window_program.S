#include "si_write_window_layout.h"

    .section .rodata.accu64.after_scopes.final.15.si_write_window,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .p2align 5
    .globl accu_sww_code, accu_sww_launch, accu_sww_marker, accu_sww_nop

accu_sww_code:
    move  $v1,$ra
    bal   1f
     nop
1:  addiu $t0,$ra,accu_sww_code-1b
    addiu $t1,$t0,SWW_CODE_BYTES
2:  cache 0x14,0($t0)
    addiu $t0,$t0,32
    bne   $t0,$t1,2b
     nop

    lw    $a1,SWW_ADDRESS($a0)
    lw    $a2,SWW_VALUE($a0)
    lw    $a3,SWW_OFFSET($a0)
    lui   $t1,0xa480
    lui   $t3,0xa430
    lui   $t4,0x1fc0
    ori   $t4,$t4,0x07c0
    move  $t8,$zero
    move  $t9,$zero
    move  $v0,$zero
    sync
    mfc0  $t5,$9
    addiu $t5,$t5,SWW_LEAD
3:  mfc0  $t0,$9
    subu  $at,$t0,$t5
    bltz  $at,3b
     nop

    bgez  $a3,.Llaunch
     nop
    bal   .Lmarker
     nop
    subu  $t5,$v0,$a3
4:  mfc0  $t0,$9
    subu  $at,$t0,$t5
    bltz  $at,4b
     nop

.Llaunch:
    mfc0  $t6,$9
    nop
accu_sww_launch:
    sw    $t4,16($t1)
    mfc0  $t7,$9
    sync
    move  $t2,$t6
    addiu $t4,$t7,SWW_IRQ_BUDGET
    bltz  $a3,.Lwait_irq
     addu $t5,$t7,$a3
    xori  $at,$a3,SWW_AFTER
    beqz  $at,.Lwait_irq
     nop

    /* Retain the last sampled clear MI and the first set MI in registers.
       The marker runs at one PC whether it is early or follows the IRQ. */
.Luntil_marker:
    mfc0  $t0,$9
    lw    $at,8($t3)
    andi  $at,$at,2
    bnez  $at,.Lirq_before_marker
     nop
    move  $t2,$t0
    subu  $at,$t0,$t5
    bltz  $at,.Luntil_marker
     nop
    bal   .Lmarker
     nop

.Lwait_irq:
    mfc0  $t0,$9
    lw    $at,8($t3)
    andi  $at,$at,2
    bnez  $at,.Lirq_seen
     nop
    move  $t2,$t0
    subu  $at,$t0,$t4
    bltz  $at,.Lwait_irq
     nop
    move  $t1,$zero
    b     .Lrecord
     addiu $a2,$zero,1

.Lirq_seen:
    mfc0  $t1,$9
    xori  $at,$a3,SWW_AFTER
    bnez  $at,.Ldone
     addiu $t5,$t1,SWW_POST_IRQ
    b     .Lmarker_deadline
     nop
.Lirq_before_marker:
    mfc0  $t1,$9
.Lmarker_deadline:
    mfc0  $t0,$9
    subu  $at,$t0,$t5
    bltz  $at,.Lmarker_deadline
     nop
    bal   .Lmarker
     nop

.Ldone:
    move  $a2,$zero
.Lrecord:
    sw    $t6,SWW_LAUNCH_LO($a0)
    sw    $t7,SWW_LAUNCH_HI($a0)
    sw    $t8,SWW_MARK_LO($a0)
    sw    $t9,SWW_MARK_HI($a0)
    sw    $v0,SWW_MARK_SYNC($a0)
    sw    $t2,SWW_IRQ_LO($a0)
    sw    $t1,SWW_IRQ_HI($a0)
    jr    $v1
     move $v0,$a2

.Lmarker:
    /* VR4300 User's Manual §4.9. CPU issue and SYNC are separate
       observations. SYNC does not expose the RDRAM write time. */
    mfc0  $t8,$9
    nop
accu_sww_marker:
    sw    $a2,0($a1)
    mfc0  $t9,$9
    sync
    mfc0  $v0,$9
    jr    $ra
     nop

    .org accu_sww_code + SWW_CODE_BYTES
accu_sww_nop:
    nop
    .set pop
