#include "si_eeprom_recovery_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set noreorder
    .set noat
    .section .rodata.si_eeprom_recovery,"a",@progbits
    .balign 32
    .globl epr_image
epr_image:
    daddiu  $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    sd      $s8,72($sp)

    move    $s0,$a0
    lw      $s4,EPR_ORIGIN($s0)
    lw      $s5,EPR_PHASE($s0)
    addiu   $s1,$s0,EPR_ACTIONS
    lui     $s2,0xa480
    lui     $s3,0xa430
    li      $s6,0x1fc007c0
    ori     $s8,$zero,EPR_TRANSFERS

    bal     1f
     nop
1:  addiu   $t0,$ra,epr_image-1b
    addiu   $t1,$t0,EPR_CODE_BYTES
    addiu   $a1,$t0,.Lrunway-epr_image+20
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop

    /* Warm the plan/sample lines. All DMA buffers are physically
       separate and are accessed through KSEG1 only by the caller. */
    addiu   $t0,$s0,0
    addiu   $t1,$s0,320
7:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,7b
     nop
    sync
    sru_refresh_poll
    beqz    $v1,.Lreturn
     nop
    sw      $v0,EPR_BANK_LO($s0)
    sw      $t7,EPR_BANK_HI($s0)
    move    $s7,$t7

.Lnext:
    lw      $t0,EPR_ADDRESS($s1)
    lw      $a2,EPR_DIRECTION($s1)
    beqz    $a2,.Ladvance
     nop
    lw      $t1,EPR_GAP($s1)
    sw      $t0,0($s2)
    sync
    addu    $t1,$t1,$s7
    addu    $a2,$a2,$s2
.Lgap:
    mfc0    $t0,$9
    subu    $t0,$t0,$t1
    bltz    $t0,.Lgap
     nop
    move    $a3,$s5
    move    $t9,$a1
    accu_count_phase_jump $s4
.Lrunway:
    .space  20,0
    b       .Lissue
     nop
.Lissue:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    sw      $s6,0($a2)
    sync
    mfc0    $t3,$9
    sw      $t0,EPR_ISSUE($s1)
    sw      $t1,EPR_ISSUE+4($s1)
    sw      $t2,EPR_ISSUE+8($s1)
    sw      $t3,EPR_ISSUE_HI($s1)

    lui     $t5,2
    addu    $t5,$t5,$t3
    move    $t7,$t2
.Lirq:
    mfc0    $t0,$9
    lw      $t1,8($s3)
    andi    $t2,$t1,2
    bnez    $t2,.Lirq_seen
     subu   $t3,$t0,$t5
    bltz    $t3,.Lirq
     move   $t7,$t0
    b       .Lreturn
     nop
.Lirq_seen:
    mfc0    $s7,$9
    lw      $t2,24($s2)
    lw      $t3,0($s2)
    sw      $t7,EPR_IRQ_LO($s1)
    sw      $s7,EPR_IRQ_HI($s1)
    sw      $t1,EPR_IRQ_MI($s1)
    sw      $t2,EPR_STATUS($s1)
    sw      $t3,EPR_CURSOR($s1)
    lw      $t1,EPR_ACK_WAIT($s1)
    addu    $t1,$t1,$s7
.Lwait_ack:
    mfc0    $t0,$9
    subu    $t2,$t0,$t1
    bltz    $t2,.Lwait_ack
     nop
    sw      $zero,24($s2)
    sync
    mfc0    $t2,$9
    lw      $t3,24($s2)
    lw      $t4,8($s3)
    sw      $t0,EPR_ACK_LO($s1)
    sw      $t2,EPR_ACK_HI($s1)
    sw      $t3,EPR_CLEARED($s1)
    sw      $t4,EPR_ACK_MI($s1)
    lw      $t0,EPR_SI_ERROR($s0)
    xor     $t3,$t3,$t0
    andi    $t3,$t3,0x100b
    andi    $t4,$t4,2
    or      $t3,$t3,$t4
    bnez    $t3,.Lreturn
     nop
.Ladvance:
    addiu   $s8,$s8,-1
    bnez    $s8,.Lnext
     addiu  $s1,$s1,EPR_ACTION_BYTES
    lui     $t0,0xa470
    lw      $t1,16($t0)
    sw      $t1,EPR_RI_END($s0)
.Lreturn:
    ori     $t0,$zero,EPR_TRANSFERS
    subu    $t0,$t0,$s8
    sw      $t0,EPR_COMPLETED($s0)
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    ld      $s8,72($sp)
    jr      $ra
     daddiu $sp,$sp,80
    .org epr_image+EPR_CODE_BYTES
