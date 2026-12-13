#include "rdram_fixtures.h"
#include "si_read_dwell_layout.h"

#define STREAM_CODE (ACCU_SCRATCH_BASE + ACCU_SI_STREAM_CODE_OFFSET)

    .section .rodata.accu64.after_scopes.final.3.si_read_stream,"a",@progbits
    .set noreorder
    .set noat
    .set mips3
    .balign 32
    .globl accu_si_stream, accu_si_stream_end
    .globl accu_si_stream_address, accu_si_stream_issue, accu_si_stream_status, accu_si_stream_poll
    .globl accu_si_stream_consume, accu_si_stream_ack, accu_si_stream_ack_word, accu_si_stream_idle_word

/* a0: KSEG1 receive buffer. a1: result. a2: iterations. a3: expected P4 word.
 * Only registers are live between the first offer and the final return. */
accu_si_stream:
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
    sd      $gp,72($sp)
    li      $t0,STREAM_CODE
.Lstream_warm:
    addiu   $t1,$t0,accu_si_stream_end-accu_si_stream
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    lui     $t0,0xa480
    sll     $t1,$a0,9
    srl     $t1,$t1,9
    lui     $t2,0x1fc0
    ori     $t2,$t2,0x07c0
    move    $t3,$zero              /* Retired iterations. */
    move    $t7,$zero              /* OR of P4 discrepancies. */
    move    $s3,$zero
    move    $s4,$zero
.Lstream_next:
    move    $s2,$s3
    move    $v0,$s4
accu_si_stream_address:
    sw      $t1,0($t0)
    mfc0    $s3,$9
accu_si_stream_issue:
    sw      $t2,4($t0)
    mfc0    $s4,$9
    bnez    $t3,.Lstream_first_status
     move   $gp,$s4
    move    $s0,$s3
    move    $s1,$s4
.Lstream_first_status:
    mfc0    $s5,$9
accu_si_stream_status:
    lw      $t4,24($t0)
.Lstream_first_branch:
    b       .Lstream_test
     move   $s7,$t4
.Lstream_poll:
    mfc0    $s5,$9
accu_si_stream_poll:
    lw      $t4,24($t0)
.Lstream_test:
    andi    $t6,$t4,3
    beqz    $t6,.Lstream_idle
     mfc0   $s6,$9
    subu    $t8,$s6,$s3
    srl     $t8,$t8,17
    beqz    $t8,.Lstream_poll
     move   $gp,$s5
    b       .Lstream_done
     nop
.Lstream_idle:
    mfc0    $v1,$9
accu_si_stream_consume:
    lw      $t9,28($a0)
    xor     $t8,$t9,$a3
    or      $t7,$t7,$t8
    mfc0    $fp,$9
accu_si_stream_ack:
    nop                            /* Patched to SI_STATUS write for ACK. */
    addiu   $t3,$t3,1
.Lstream_after_ack:
    addiu   $a2,$a2,-1
    bnez    $a2,.Lstream_next
     nop

.Lstream_done:
    mfc0    $t8,$9
    sw      $s0,0($a1)
    sw      $s1,4($a1)
    sw      $s2,8($a1)
    sw      $v0,12($a1)
    sw      $s3,16($a1)
    sw      $s4,20($a1)
    sw      $gp,24($a1)
    sw      $s6,28($a1)
    sw      $v1,32($a1)
    sw      $fp,36($a1)
    sw      $s7,40($a1)
    sw      $t4,44($a1)
    sw      $t9,48($a1)
    sw      $t3,52($a1)
    sw      $t7,56($a1)
    sw      $t8,60($a1)

    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $fp,64($sp)
    ld      $gp,72($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32
accu_si_stream_end:
accu_si_stream_ack_word:
    sw      $zero,24($t0)
accu_si_stream_idle_word:
    move    $t4,$zero

    .balign 32
    .globl accu_si_dwell_end
/* SST2 keeps the offer, STATUS loop and P4 consume at the SST1 PCs.
 * Branch patches enter these hooks only in the ordinal scope. */
.Ldwell_first:
    addiu   $t8,$a2,-1
    bnez    $t8,.Lstream_test
     nop
    move    $s0,$s5                 /* First STATUS bracket in SST2. */
    mfc0    $s1,$9
    lw      $t8,SI_DWELL_TAP($a1)
    beqz    $t8,.Lstream_test
     move   $t6,$s3                 /* Pre-offer lower bound. */
    addiu   $v1,$t8,-SI_DWELL_TAP_IRQ
    bnez    $v1,.Ldwell_beat
     lui    $at,0xa430
.Ldwell_irq:
    mfc0    $t8,$9
    lw      $t9,8($at)
    mfc0    $fp,$9
    andi    $v1,$t9,2
    bnez    $v1,.Ldwell_edge
     nop
    subu    $v1,$fp,$s3
    srl     $v1,$v1,17
    beqz    $v1,.Ldwell_irq
     move   $t6,$t8
    b       .Lstream_poll
     nop
.Ldwell_beat:
    mfc0    $t8,$9
    ld      $t9,56($a0)              /* Only the expected zero beat ends the wait. */
    mfc0    $fp,$9
    beqz    $t9,.Ldwell_edge
     nop
    subu    $v1,$fp,$s3
    srl     $v1,$v1,17
    beqz    $v1,.Ldwell_beat
     move   $t6,$t8
    b       .Lstream_poll
     nop
.Ldwell_edge:
    sw      $t6,SI_DWELL_TAP_NEGATIVE($a1)
    sw      $t8,SI_DWELL_TAP_LO($a1)
    sw      $fp,SI_DWELL_TAP_HI($a1)
    dsrl32  $t6,$t9,0
    sw      $t6,SI_DWELL_TAP_UPPER($a1)
    b       .Lstream_poll
     sw     $t9,SI_DWELL_TAP_LOWER($a1)

.Ldwell_ack:
    addiu   $t8,$a2,-1
    bnez    $t8,.Ldwell_between
     lui    $at,0xa430
    lw      $t6,8($at)
    sw      $t6,SI_DWELL_MI_BEFORE_ACK($a1)
    b       .Lstream_after_ack
     sw     $zero,24($t0)
.Ldwell_between:
    sw      $zero,24($t0)
    lw      $t8,SI_DWELL_COPY($a1)
    mfc0    $t6,$9
    beqz    $t8,.Ldwell_work_done
     move   $v1,$zero
    addiu   $t8,$a0,64
    move    $t9,$a0
.Ldwell_copy:
    lw      $at,0($t9)
    addiu   $t9,$t9,4
    bne     $t9,$t8,.Ldwell_copy
     addu   $v1,$v1,$at
.Ldwell_work_done:
    mfc0    $t9,$9
    addiu   $at,$a2,-2
    bnez    $at,.Ldwell_gate
     lw     $t8,SI_DWELL_REQUEST($a1)
    sw      $s6,SI_DWELL_PREVIOUS_IDLE($a1)
    sw      $t6,SI_DWELL_WORK_LO($a1)
    sw      $t9,SI_DWELL_WORK_HI($a1)
    sw      $v1,SI_DWELL_COPY_SUM($a1)
    addiu   $a0,$a0,SI_DWELL_DEST_DELTA
    addiu   $t1,$t1,SI_DWELL_DEST_DELTA
.Ldwell_gate:
    mfc0    $t9,$9
    subu    $t9,$t9,$s6
    sltu    $t9,$t9,$t8
    bnez    $t9,.Ldwell_gate
     nop
    b       .Lstream_after_ack
     nop
    .balign 32
accu_si_dwell_end:

    .globl accu_si_dwell_patches
accu_si_dwell_patches:
    .word .Lstream_warm-accu_si_stream
    addiu $t1,$t0,accu_si_dwell_end-accu_si_stream
    .word .Lstream_first_branch-accu_si_stream
    .word 0x10000000 | (((.Ldwell_first - .Lstream_first_branch - 4) >> 2) & 0xffff)
    .word accu_si_stream_ack-accu_si_stream
    .word 0x10000000 | (((.Ldwell_ack - accu_si_stream_ack - 4) >> 2) & 0xffff)
