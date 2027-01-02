#include "sp_rdram_product_return_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set noreorder
    .set noat
    .section .rodata.sp_rdram_product_return,"a",@progbits
    .balign 32
    .globl rpt_runner, rpt_leaf, rpt_short

rpt_runner:
    sd      $ra,0($a0)
    sd      $s0,8($a0)
    sd      $s1,16($a0)
    sd      $s2,24($a0)
    sd      $s3,32($a0)
    sd      $s4,40($a0)
    sd      $s5,48($a0)
    sd      $s6,56($a0)
    sd      $s7,64($a0)
    move    $s0,$a0
    lw      $s2,RPT_WRAPPER_PC($s0)
    lw      $s3,RPT_PHASE($s0)
    lw      $s6,RPT_ORIGIN($s0)
    lw      $a3,RPT_AGE($s0)
    li      $t0,RPT_CODE
    addiu   $t1,$t0,RPT_CODE_BYTES
    addiu   $s1,$t0,.Lclose-rpt_runner
    li      $s4,RPT_LEAF
    li      $a1,RPT_OUTPUT
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    /* Clear both halves with one producer before the long warm gate.
       Adjacent explicit HI and LO writes have VR4300 hazards (UM ch. 16). */
    multu   $zero,$zero
    nop
    nop

    /* Guard the launch after warming. The canary read primes the
       same RI row as the wrapper and the two posted output words. */
    sru_refresh_poll
    sw      $v0,RPT_BANK($s0)
    sw      $t7,RPT_BANK+4($s0)
    beqz    $v1,.Lrestore
     addu   $t1,$t7,$a3
    lw      $t2,16($t9)
    sw      $t2,RPT_RI_OPEN($s0)
    lw      $s7,-4($a1)
    li      $t0,RPT_GUARD
    bne     $s7,$t0,.Lrestore
     move   $s7,$zero
2:  mfc0    $t0,$9
    subu    $t0,$t0,$t1
    bltz    $t0,2b
     nop
    move    $a3,$s3
    li      $t9,RPT_CODE
    addiu   $t9,$t9,.Lrunway-rpt_runner+20
    accu_count_phase_jump $s6
.Lrunway:
    .space 20,0
    b       .Lopen
     nop
.Lopen:
    li      $t2,RPT_A
    li      $t3,RPT_B
    li      $t4,RPT_HI
    li      $t5,RPT_LO
    /* The phase gate uses these registers before the short leaf. */
    move    $t6,$zero
    move    $t7,$zero
    nop
    nop
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $a2,$9
    jr      $s2
     nop
.Lclose:
    mfc0    $t8,$9
    nop
    nop
    mfc0    $t9,$9
    nop
    nop
    mfc0    $a3,$9
    sync
    lui     $s1,0xa470
    lw      $s2,16($s1)
    mfc0    $s3,$9
    mfhi    $s4
    mflo    $s6
    sw      $s2,RPT_RI_CLOSE($s0)
    sw      $s3,RPT_RI_END($s0)
    sw      $t0,RPT_OPEN($s0)
    sw      $t1,RPT_OPEN+4($s0)
    sw      $a2,RPT_OPEN+8($s0)
    sw      $t8,RPT_CLOSE($s0)
    sw      $t9,RPT_CLOSE+4($s0)
    sw      $a3,RPT_CLOSE+8($s0)
    sw      $v0,RPT_CALL($s0)
    sw      $v1,RPT_RETURN($s0)
    sw      $s5,RPT_LINK($s0)
    sw      $s7,RPT_RETURNED($s0)
    sw      $t6,RPT_PRODUCT_HI($s0)
    sw      $t7,RPT_PRODUCT_LO($s0)
    sw      $s4,RPT_HILO_HI($s0)
    sw      $s6,RPT_HILO_LO($s0)
    ori     $t0,$zero,1
    sw      $t0,RPT_DONE($s0)
.Lrestore:
    ld      $ra,0($s0)
    ld      $s1,16($s0)
    ld      $s2,24($s0)
    ld      $s3,32($s0)
    ld      $s4,40($s0)
    ld      $s5,48($s0)
    ld      $s6,56($s0)
    ld      $s7,64($s0)
    jr      $ra
     ld     $s0,8($s0)

    .org rpt_runner+RPT_WRAPPER
    /* Both aliases execute the same instructions. The first Count
       after the leaf records return before any load or synchronization. */
    mfc0    $v0,$9
    nop
    jalr    $s5,$s4
     nop
    mfc0    $v1,$9
    jr      $s1
     nop
    .org rpt_runner+RPT_CODE_BYTES

rpt_leaf:
    multu   $t2,$t3
    mfhi    $t6
    sw      $t6,0($a1)
    mflo    $t7
    sw      $t7,4($a1)
    jr      $s5
     addiu  $s7,$s7,1
    nop
    .org rpt_leaf+RPT_LEAF_BYTES

rpt_short:
    jr      $s5
     addiu  $s7,$s7,1
    .org rpt_short+RPT_LEAF_BYTES

    .globl rpt_precomputed
rpt_precomputed:
    nop
    or      $t6,$t4,$zero
    nop
    or      $t7,$t5,$zero
