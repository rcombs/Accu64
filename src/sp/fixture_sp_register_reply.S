#include "sp_register_reply_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .section .rodata.sp_register_reply,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl srr_cpu, srr_offer
srr_cpu:
    addiu   $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $fp,64($sp)
    move    $s0,$a0
    lw      $s1,SRR_P_ORIGIN($a1)
    lw      $s2,SRR_P_PHASE($a1)
    lw      $s3,SRR_P_OFFER($a1)
    lw      $s4,SRR_P_LENGTH($a1)
    lw      $s5,SRR_P_PRIME($a1)
    lw      $s6,SRR_P_OBSERVER($a1)
    lw      $fp,SRR_P_TAIL($a1)
    lw      $a0,SRR_P_FIRST($a1)
    lw      $a3,SRR_P_COUNT($a1)
    lw      $a1,SRR_P_PERIOD($a1)
    move    $s7,$a2

    /* Prepare all live lines after the stack and plan accesses. No
       further stack or plan traffic occurs before the terminal read. */
    .irp off,0,16,32,48,64,80,96,112,128,144,160,176,192,208,224
    lw      $t0,\off($s0)
    .endr
    addiu   $t0,$a2,SRR_CODE_BYTES
1:  cache   0x14,0($a2)
    addiu   $a2,$a2,32
    bne     $a2,$t0,1b
     nop
    move    $a2,$a3
    sru_refresh_poll 4096
    sw      $v0,SRR_EDGE($s0)
    sw      $t7,SRR_EDGE+4($s0)
    beqz    $v1,.Lreturn
     addiu  $t7,$t7,SRR_AGE
    lw      $t0,16($t9)
    sw      $t0,SRR_RI($s0)
.Lalign:
    mfc0    $t0,$9
    subu    $t0,$t0,$t7
    bltz    $t0,.Lalign
     nop
    lw      $t0,0($s5)              /* Open the first data page. */
    lui     $s5,0xa404
    move    $a3,$s2
    addiu   $t9,$s7,.Lopening-srr_cpu+20
    accu_count_phase_jump $s1
.Lopening:
    .space  20,0
    b       .Loffer
     nop
    .balign 32
.Loffer:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    mfc0    $t3,$9
srr_offer:
    sw      $s4,0($s3)              /* NOP for the no-DMA arm. */
    sync
    mfc0    $s1,$9
    sw      $t0,SRR_OPEN($s0)
    sw      $t1,SRR_OPEN+4($s0)
    sw      $t2,SRR_OPEN+8($s0)
    sw      $t3,SRR_RELEASE($s0)
    sw      $s1,SRR_RELEASE+4($s0)
    addu    $s2,$s1,$a0
    addiu   $s3,$s0,SRR_TAPS
    addu    $fp,$fp,$s1

    /* Each arm follows the same Count schedule. The only difference
       inside a slot is the one device read or its no-read control.
       Consume the load result before taking the close stamp. */
.Ltap_wait:
    mfc0    $t0,$9
    subu    $t1,$t0,$s2
    bltz    $t1,.Ltap_wait
     nop
    beqz    $s6,2f
     mfc0   $t0,$9
    lw      $t1,0($s6)
    xori    $t1,$t1,1
    b       3f
     xori   $t1,$t1,1
2:  move    $t1,$zero
3:  mfc0    $t2,$9
    sw      $t0,0($s3)
    sw      $t1,4($s3)
    sw      $t2,8($s3)
    addiu   $s3,$s3,12
    addiu   $a2,$a2,-1
    bnez    $a2,.Ltap_wait
     addu   $s2,$s2,$a1

    /* Terminal STATUS reads are identical for all arms. Keep the
       last BUSY and first idle read brackets. Poll no RI while busy. */
.Ltail_wait:
    mfc0    $t0,$9
    subu    $t1,$t0,$fp
    bltz    $t1,.Ltail_wait
     nop
.Ltail:
    mfc0    $t0,$9
    lw      $t1,16($s5)
    andi    $t3,$t1,4
    mfc0    $t2,$9
    beqz    $a2,4f
     nop
    b       5f
     nop
4:  sw      $t0,SRR_FIRST($s0)
    sw      $t1,SRR_FIRST+4($s0)
    sw      $t2,SRR_FIRST+8($s0)
    ori     $a2,$zero,1
5:
    beqz    $t3,.Lidle
     subu   $t3,$t2,$s1
    sw      $t0,SRR_BUSY($s0)
    sw      $t1,SRR_BUSY+4($s0)
    sw      $t2,SRR_BUSY+8($s0)
    sltiu   $t3,$t3,SRR_LIMIT
    bnez    $t3,.Ltail
     nop
    b       .Lreturn
     nop
.Lidle:
    sw      $t0,SRR_IDLE($s0)
    sw      $t1,SRR_IDLE+4($s0)
    sw      $t2,SRR_IDLE+8($s0)
    lui     $t9,0xa470
    mfc0    $t0,$9
    lw      $t1,16($t9)
    mfc0    $t2,$9
    sw      $t0,SRR_POST($s0)
    sw      $t1,SRR_POST+4($s0)
    sw      $t2,SRR_POST+8($s0)
.Lreturn:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $fp,64($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .org srr_cpu+SRR_CODE_BYTES
    .set pop
