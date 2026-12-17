#include "ri_bank_status_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.ri_bank_status_worker,"a",@progbits
    .balign 32
    .globl rbs_image, rbs_end, rbs_sample, rbs_access, rbs_status, rbs_last, rbs_edge_access

    .macro rbs_tags output
    li      $t3,RBS_CODE
    addiu   $t3,$t3,rbs_sample-rbs_image
    addiu   $t4,$t3,32*RBS_READS
    addiu   $t5,$a1,\output
1:  cache   0x04,0($t3)
    addiu   $t3,$t3,32
    addiu   $t5,$t5,4
    mfc0    $t6,$28
    bne     $t3,$t4,1b
     sw     $t6,-4($t5)
    .endm

rbs_image:
    sd      $s0,RBS_SAVED($a1)
    sd      $s1,RBS_SAVED+8($a1)
    sd      $s2,RBS_SAVED+16($a1)
    sd      $s3,RBS_SAVED+24($a1)
    sd      $s4,RBS_SAVED+32($a1)
    sd      $s5,RBS_SAVED+40($a1)
    sd      $s6,RBS_SAVED+48($a1)
    sd      $s7,RBS_SAVED+56($a1)
    sd      $fp,RBS_SAVED+64($a1)
    mfc0    $t6,$28
    mfc0    $t7,$29
    sw      $t6,RBS_SAVE_TAG($a1)
    sw      $t7,RBS_SAVE_TAG+4($a1)
    li      $t3,RBS_CODE
    addiu   $t4,$t3,RBS_CODE_BYTES
1:  cache   0x14,0($t3)
    addiu   $t3,$t3,32
    bne     $t3,$t4,1b
     nop
    rbs_tags RBS_IPRE
    li      $t8,RBS_PORT
    li      $t9,0xa00d7000+RBS_SCRUB
    lw      $t0,0($t9)
    lui     $t3,0x10
    addu    $t9,$t9,$t3
    lw      $t0,0($t9)
    sync
    li      $s5,RBS_SENTINEL

    .balign 32
rbs_sample:
    /* Last data producer is the uncached priming read. All three
       variants use identical barriers and Count positions. No
       record stores occur before the final status return. */
    mfc0    $v1,$9
    lw      $fp,0($a0)
    mfc0    $v0,$9
    sync
    mfc0    $s0,$9
rbs_status:
    lw      $s1,0($t8)
    mfc0    $s2,$9
    mfc0    $s3,$9
rbs_access:
    nop                         /* LW s5,0(a2), SW a3,0(a2), or NOP. */
    mfc0    $s4,$9
    sync
    mfc0    $s6,$9
    mfc0    $s7,$9
    lw      $t0,0($t8)
    mfc0    $t1,$9
    mfc0    $t2,$9
    lw      $t3,0($a0)
    mfc0    $t4,$9
    sync
    mfc0    $t5,$9
    lw      $t6,0($t8)
rbs_last:
    mfc0    $t7,$9
    sw      $v1,RBS_PRIME($a1)
    sw      $fp,RBS_PRIME+4($a1)
    sw      $v0,RBS_PRIME+8($a1)
    sw      $s0,RBS_BEFORE($a1)
    sw      $s1,RBS_BEFORE+4($a1)
    sw      $s2,RBS_BEFORE+8($a1)
    sw      $s3,RBS_OPERATION($a1)
    sw      $s5,RBS_OPERATION+4($a1)
    sw      $s4,RBS_OPERATION+8($a1)
    sw      $s6,RBS_DRAIN($a1)
    sw      $s7,RBS_AFTER($a1)
    sw      $t0,RBS_AFTER+4($a1)
    sw      $t1,RBS_AFTER+8($a1)
    sw      $t2,RBS_RETURN($a1)
    sw      $t3,RBS_RETURN+4($a1)
    sw      $t4,RBS_RETURN+8($a1)
    sw      $t5,RBS_RETURN_STA($a1)
    sw      $t6,RBS_RETURN_STA+4($a1)
    sw      $t7,RBS_RETURN_STA+8($a1)
    rbs_tags RBS_IPOST
    lw      $t6,RBS_SAVE_TAG($a1)
    lw      $t7,RBS_SAVE_TAG+4($a1)
    mtc0    $t6,$28
    mtc0    $t7,$29
    ld      $s0,RBS_SAVED($a1)
    ld      $s1,RBS_SAVED+8($a1)
    ld      $s2,RBS_SAVED+16($a1)
    ld      $s3,RBS_SAVED+24($a1)
    ld      $s4,RBS_SAVED+32($a1)
    ld      $s5,RBS_SAVED+40($a1)
    ld      $s6,RBS_SAVED+48($a1)
    ld      $s7,RBS_SAVED+56($a1)
    ld      $fp,RBS_SAVED+64($a1)
    jr      $ra
     nop

    /* Next observed BANK flip. Each last/first Count pair encloses
       the reads. The overall bound also covers a missed toggle. */
    .macro rbs_next_bank lo,hi,raw,previous,opening
    move    \lo,\opening
1:  mfc0    $t7,$9
    lw      \raw,0($t0)
    mfc0    \hi,$9
    xor     $t9,\raw,\previous
    and     $t9,$t9,$t2
    bnez    $t9,2f
     subu   $t9,\hi,$s1
    sltiu   $t9,$t9,RBS_EDGE_LIMIT
    bnez    $t9,1b
     move   \lo,$t7
    b       rbs_edge_timeout
     nop
2:
    .endm

    .org rbs_image+RBS_EDGE
rbs_edge:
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
    li      $t3,RBS_CODE+RBS_EDGE
    li      $t4,RBS_CODE+RBS_CODE_BYTES
1:  cache   0x14,0($t3)
    addiu   $t3,$t3,32
    bne     $t3,$t4,1b
     nop
    li      $t0,0xa4700010
    li      $t1,RBS_PORT
    lui     $t2,1
    li      $t3,0xa00d7000+RBS_SCRUB
    lw      $t8,0($t3)
    lui     $t4,0x10
    addu    $t3,$t3,$t4
    lw      $t8,0($t3)
    andi    $fp,$a2,4
    sll     $fp,$fp,14          /* Desired starting BANK. */
    andi    $a2,$a2,3           /* 0 sham, 1 or 2 observed flips. */
    mfc0    $t8,$9
    lw      $s2,0($t0)
    mfc0    $s0,$9
1:  mfc0    $t7,$9
    lw      $t3,0($t0)
    mfc0    $s1,$9
    xor     $t9,$s2,$t3
    and     $t9,$t9,$t2
    beqz    $t9,2f
     and    $t9,$t3,$t2
    beq     $t9,$fp,3f
     nop
2:  subu    $t9,$s1,$t8
    sltiu   $t9,$t9,RBS_EDGE_LIMIT
    move    $s2,$t3
    bnez    $t9,1b
     move   $s0,$t7
    b       rbs_edge_timeout
     nop
3:  move    $s2,$t3
    lw      $s7,0($a0)
    mfc0    $s3,$9
rbs_edge_access:
    nop                         /* LW a3,0(a0) or SW a3,0(a0). */
    sync
    mfc0    $s4,$9
    lw      $s5,0($t1)
    mfc0    $s6,$9
    move    $v0,$zero
    move    $v1,$zero
    move    $t3,$s2
    move    $t4,$zero
    move    $t5,$zero
    beqz    $a2,4f
     move   $t6,$s2
    rbs_next_bank $v0,$v1,$t3,$s2,$s0
    addiu   $a2,$a2,-1
    beqz    $a2,5f
     move   $t6,$t3
    rbs_next_bank $t4,$t5,$t6,$t3,$v0
    b       5f
     nop
4:  mfc0    $t9,$9               /* Same-BANK sham, bounded by the clock. */
    subu    $t9,$t9,$s6
    sltiu   $t9,$t9,64
    bnez    $t9,4b
     nop
5:  mfc0    $fp,$9
    lw      $t8,0($t1)
    mfc0    $t9,$9
    mfc0    $t1,$9
    lw      $t2,0($a0)
    mfc0    $a2,$9
    lw      $a3,0($t0)
    sw      $s0,0($a1)
    sw      $s1,4($a1)
    sw      $s2,8($a1)
    sw      $s3,12($a1)
    sw      $s4,16($a1)
    sw      $s5,20($a1)
    sw      $s6,24($a1)
    sw      $v0,28($a1)
    sw      $v1,32($a1)
    sw      $t3,36($a1)
    sw      $t4,40($a1)
    sw      $t5,44($a1)
    sw      $t6,48($a1)
    sw      $fp,52($a1)
    sw      $t8,56($a1)
    sw      $t9,60($a1)
    sw      $t1,64($a1)
    sw      $t2,68($a1)
    sw      $a2,72($a1)
    sw      $a3,76($a1)
    sw      $s7,80($a1)
    b       rbs_edge_return
     li     $v0,1
rbs_edge_timeout:
    move    $v0,$zero
rbs_edge_return:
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
    .org rbs_image+RBS_CODE_BYTES
rbs_end:
    .set pop
