#include "dirty_victim_retry_layout.h"
#include "cpu/count_phase_gate.inc"

    .set noreorder
    .section .rodata.dirty_victim_retry,"a",@progbits
    .balign 32
    .globl dvr_image,dvr_end,dvr_gate_stamp,dvr_demand,dvr_issue,dvr_load,dvr_publish
dvr_image:
    b       .Lprepare
     nop
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lgate_stamps
     nop
    .balign 32
.Lgate_stamps:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
dvr_gate_stamp:
    mfc0    $t0,$9
    /* The offer is installed in the otherwise empty runway, out of
       the demand-to-successor path. SP length and address registers
       are prepared before the guarded RI edge. */
    .org dvr_image+DVR_DEMAND-36
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    nop
    nop
    mfc0    $t7,$9
dvr_demand:
    /* MWB1's last slot and following zero-gap, no-SYNC successor.
       VR4300 User's Manual §4.6.5 describes the dependent load use. */
    lw      $v0,HWP_LAST*HWP_STEP($s2)
    or      $v0,$v0,$zero
    b       dvr_issue
     move   $s3,$v0
dvr_issue:
    mfc0    $t2,$9
    nop
    mfc0    $t3,$9
    b       .Lread
     nop
    .org dvr_image+DVR_SUCCESSOR-4
.Lread:
    mfc0    $t4,$9
dvr_load:
    lw      $v0,0($s6)
    or      $v0,$v0,$zero
    mfc0    $t8,$9
    nop
    nop
    mfc0    $t9,$9
    nop
    nop
    mfc0    $v1,$9
dvr_publish:
    sw      $a1,DVR_EDGE($s0)
    sw      $a2,DVR_EDGE+4($s0)
    sw      $a0,DVR_RI($s0)
    sw      $t0,DVR_OFFER($s0)
    sw      $t1,DVR_OFFER+4($s0)
    sw      $t5,DVR_OPEN($s0)
    sw      $t6,DVR_OPEN+4($s0)
    sw      $t7,DVR_OPEN+8($s0)
    sw      $t2,DVR_ISSUE($s0)
    sw      $t4,DVR_READ_OPEN($s0)
    sw      $t8,DVR_CLOSE($s0)
    sw      $t9,DVR_CLOSE+4($s0)
    sw      $v1,DVR_CLOSE+8($s0)
    sw      $s3,DVR_DEMAND_WORD($s0)
    sw      $v0,DVR_VALUE($s0)
    cache   0x05,HWP_LAST*HWP_STEP($s1)
    nop
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,DVR_POST_TAG($s0)
.Lreturn:
    /* The demand normally evicts the only potentially dirty scratch
       line. Discard it on a failed setup as well. */
    mtc0    $zero,$28
    mtc0    $zero,$29
    cache   0x09,HWP_LAST*HWP_STEP($s1)
    lw      $t0,64($sp)
    lw      $t1,68($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     daddiu $sp,$sp,80

.Lprepare:
    daddiu  $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,64($sp)
    sw      $t1,68($sp)
    move    $s0,$a0
    li      $s1,ACCU_SCRATCH_BASE+HCM_DATA_OFFSET
    li      $s2,ACCU_SCRATCH_BASE+HCM_PEER_OFFSET
    lw      $s3,DVR_DIRTY($a1)
    lw      $s6,DVR_TARGET($a1)
    lw      $s7,DVR_ORIGIN($a1)
    lw      $a3,DVR_PHASE($a1)
    lui     $s4,0xa404
    ori     $s5,$zero,DVR_DMA_BYTES-1

    /* MWB1 final-line-only preparation, including the peer at slot 16.
       All live instructions are filled after the last primer. */
    move    $t0,$s1
    ori     $t2,$zero,HWP_SLOTS
1:  cache   0x01,0($t0)
    addiu   $t3,$t2,-(HWP_SLOTS-HWP_EARLY)
    bnez    $t3,2f
     move   $t1,$t0
    addiu   $t1,$s2,HWP_EARLY*HWP_STEP
2:  lw      $t5,0($t1)
    addiu   $t2,$t2,-1
    bnez    $t2,1b
     addiu  $t0,$t0,HWP_STEP
    li      $t4,HCM_DIRTY_WORD
    beqz    $s3,3f
     nop
    sw      $t4,HWP_LAST*HWP_STEP($s1)
3:  cache   0x05,HWP_LAST*HWP_STEP($s1)
    nop
    nop
    nop
    mfc0    $t2,$28
    sw      $t2,DVR_PRE_TAG($s0)
    li      $t0,HCM_CODE
    addiu   $t1,$t0,dvr_end-dvr_image
4:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,4b
     nop

    lui     $v0,0xa470
    lui     $t6,1
    mfc0    $t0,$9
    lw      $t1,16($v0)
    addiu   $v1,$t0,20000
5:  mfc0    $a1,$9
    lw      $a0,16($v0)
    mfc0    $a2,$9
    xor     $t5,$t1,$a0
    and     $t5,$t5,$a0
    and     $t5,$t5,$t6
    bnez    $t5,6f
     subu   $t5,$a2,$v1
    bltz    $t5,5b
     move   $t1,$a0
    b       .Lreturn
     nop
6:  addiu   $t3,$a2,384
7:  mfc0    $t2,$9
    subu    $t2,$t2,$t3
    bltz    $t2,7b
     nop
    li      $t9,HCM_CODE+.Lrunway-dvr_image+20
    accu_count_phase_jump $s7
    .balign 32
dvr_end:

#include "dirty_victim_publication_program.inc"
