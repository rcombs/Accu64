#include "ri_bank_progressive_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.ri_bank_progressive_worker,"a",@progbits
    .balign 32
    .globl rbp_image, rbp_end, rbp_offer

    /* Bound an observed toggle and the largest aperture across
       consecutive reads. An unchanged line does not consume a cut. */
    .macro rbp_next lo, word, hi, prior, opening
    move    \lo,\opening
1:  mfc0    $t4,$9
    lw      \word,0($t0)
    mfc0    \hi,$9
    subu    $t5,\hi,\lo
    sltu    $t6,$a3,$t5
    beqz    $t6,9f
     nop
    move    $a3,$t5
9:
    xor     $t5,\word,\prior
    and     $t5,$t5,$t3
    bnez    $t5,2f
     subu   $t5,\hi,\opening
    sltiu   $t5,$t5,RBP_EDGE_WAIT
    bnez    $t5,1b
     move   \lo,$t4
    b       rbp_timeout
     nop
2:
    .endm

rbp_image:
    sd      $s0,RBP_SAVED+0($a1)
    sd      $s1,RBP_SAVED+8($a1)
    sd      $s2,RBP_SAVED+16($a1)
    sd      $s3,RBP_SAVED+24($a1)
    sd      $s4,RBP_SAVED+32($a1)
    sd      $s5,RBP_SAVED+40($a1)
    sd      $s6,RBP_SAVED+48($a1)
    sd      $s7,RBP_SAVED+56($a1)
    sd      $fp,RBP_SAVED+64($a1)
    li      $t4,RBS_CODE
    li      $t5,RBS_CODE+RBS_CODE_BYTES
1:  cache   0x14,0($t4)
    addiu   $t4,$t4,32
    bne     $t4,$t5,1b
     nop

    li      $t0,0xa4700010
    li      $t1,RBS_PORT
    li      $t2,0xa4400010
    lui     $t3,1
    mfc0    $t7,$9
    li      $t6,1100000
    /* Use CURRENT itself. Neither the stale compare latch nor Cause
       can admit a visit during vertical blank. */
1:  lw      $t4,0($t2)
    andi    $t4,$t4,0x3fe
    addiu   $t5,$t4,-RBP_FIRST_LINE
    sltiu   $t5,$t5,RBP_LAST_GATE-RBP_FIRST_LINE
    bnez    $t5,2f
     mfc0   $t4,$9
    subu    $t4,$t4,$t7
    sltu    $t4,$t4,$t6
    bnez    $t4,1b
     nop
    b       rbp_timeout
     nop

2:  andi    $t6,$a2,RBP_SELECT_BANK
    sll     $t6,$t6,14
    mfc0    $t7,$9
    mfc0    $s0,$9
    lw      $t9,0($t0)
1:  mfc0    $t4,$9
    lw      $s1,0($t0)
    mfc0    $s2,$9
    xor     $t5,$s1,$t9
    and     $t5,$t5,$t3
    beqz    $t5,2f
     and    $t5,$s1,$t3
    beq     $t5,$t6,3f
     nop
2:  move    $t9,$s1
    subu    $t5,$s2,$t7
    sltiu   $t5,$t5,RBP_ANCHOR_WAIT
    bnez    $t5,1b
     move   $s0,$t4
    b       rbp_timeout
     nop

3:  sw      $s0,RBP_START+0($a1)
    sw      $s1,RBP_START+4($a1)
    sw      $s2,RBP_START+8($a1)
    move    $t9,$s1
    mfc0    $t4,$9
    lw      $t5,0($t2)
    mfc0    $t6,$9
    sw      $t4,RBP_OPEN_BEAM+0($a1)
    sw      $t5,RBP_OPEN_BEAM+4($a1)
    sw      $t6,RBP_OPEN_BEAM+8($a1)
    /* Switch to a different page in the target bank, then prime the
       tested row. This cleans any inherited state in that bank. */
    lw      $t4,RBS_SCRUB($a0)
    lw      $t4,0($a0)
    sw      $t4,RBP_PRIME($a1)
    sync
    mfc0    $t4,$9
    lw      $t5,0($t1)
    mfc0    $t6,$9
    sw      $t4,RBP_CLEAN+0($a1)
    sw      $t5,RBP_CLEAN+4($a1)
    sw      $t6,RBP_CLEAN+8($a1)
1:  mfc0    $s0,$9
    subu    $t4,$s0,$s2
    sltiu   $t4,$t4,RBP_START_AGE
    bnez    $t4,1b
     nop

    /* No sample or stack stores from the offer through the last
       observation. Poll RI alone between cuts. */
rbp_offer:
    nop                         /* Same-value SW a3,0(a0) or sham. */
    sync
    mfc0    $s1,$9
    mfc0    $s2,$9
    lw      $s3,0($t1)
    mfc0    $s4,$9
    andi    $t4,$a2,3
    move    $s5,$zero
    move    $s6,$zero
    move    $s7,$zero
    move    $fp,$zero
    move    $v0,$zero
    move    $a3,$zero            /* Maximum aperture between RI reads. */
    beqz    $t4,3f
     move   $v1,$zero
    rbp_next $s5,$s6,$s7,$t9,$s4
    andi    $t4,$a2,2
    beqz    $t4,3f
     nop
    rbp_next $fp,$v0,$v1,$s6,$s7
3:  mfc0    $t4,$9
    lw      $t5,0($t1)
    mfc0    $t6,$9
    mfc0    $t7,$9
    lw      $t8,0($t2)
    mfc0    $t9,$9
    andi    $t2,$a2,RBP_COST
    beqz    $t2,5f
     nop
    /* A separate visit compares the primed row with a different page
       of the same bank. Both use this load at the same gated PC. */
    andi    $t2,$a2,RBP_SAME_ROW
    bnez    $t2,7f
     nop
    addiu   $a0,$a0,RBS_ROW
7:
    move    $t3,$s4
    andi    $t2,$a2,3
    beqz    $t2,4f
     nop
    andi    $t2,$a2,2
    beqz    $t2,4f
     move   $t3,$s7
    move    $t3,$v1
4:  mfc0    $a2,$9
    subu    $t2,$a2,$t3
    sltiu   $t2,$t2,RBP_READ_AGE
    bnez    $t2,4b
     nop
    lw      $t3,0($a0)
    mfc0    $t2,$9
    move    $a0,$a3
    b       6f
     move   $a3,$t2
5:  move    $a2,$zero
    move    $a0,$a3
    move    $t3,$zero
    move    $a3,$zero
6:  lw      $t2,0($t0)
    sw      $s0,RBP_OFFER+0($a1)
    sw      $s1,RBP_OFFER+4($a1)
    sw      $s2,RBP_DIRTY+0($a1)
    sw      $s3,RBP_DIRTY+4($a1)
    sw      $s4,RBP_DIRTY+8($a1)
    sw      $s5,RBP_EDGE1+0($a1)
    sw      $s6,RBP_EDGE1+4($a1)
    sw      $s7,RBP_EDGE1+8($a1)
    sw      $fp,RBP_EDGE2+0($a1)
    sw      $v0,RBP_EDGE2+4($a1)
    sw      $v1,RBP_EDGE2+8($a1)
    sw      $t4,RBP_AFTER+0($a1)
    sw      $t5,RBP_AFTER+4($a1)
    sw      $t6,RBP_AFTER+8($a1)
    sw      $t7,RBP_CLOSE_BEAM+0($a1)
    sw      $t8,RBP_CLOSE_BEAM+4($a1)
    sw      $t9,RBP_CLOSE_BEAM+8($a1)
    sw      $a2,RBP_SUCCESSOR+0($a1)
    sw      $t3,RBP_SUCCESSOR+4($a1)
    sw      $a3,RBP_SUCCESSOR+8($a1)
    sw      $t2,RBP_END_RI($a1)
    sw      $a0,RBP_POLL_GAP($a1)
    b       rbp_return
     li     $v0,1
rbp_timeout:
    move    $v0,$zero
rbp_return:
    ld      $s0,RBP_SAVED+0($a1)
    ld      $s1,RBP_SAVED+8($a1)
    ld      $s2,RBP_SAVED+16($a1)
    ld      $s3,RBP_SAVED+24($a1)
    ld      $s4,RBP_SAVED+32($a1)
    ld      $s5,RBP_SAVED+40($a1)
    ld      $s6,RBP_SAVED+48($a1)
    ld      $s7,RBP_SAVED+56($a1)
    ld      $fp,RBP_SAVED+64($a1)
    jr      $ra
     nop

    .org rbp_image+RBS_CODE_BYTES
rbp_end:
    .set pop
