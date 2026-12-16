#include "rdp_horizontal_refill_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.92.horizontal_refill_image,"a",@progbits
    .balign 32
    .globl accu_horizontal_refill_image
accu_horizontal_refill_image:
    addiu   $sp,$sp,-96
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    sd      $fp,72($sp)
    sd      $gp,80($sp)
    move    $s0,$a0
    move    $s1,$a1
    move    $s2,$a2
    move    $s3,$a3
    bgezal  $zero,1f
     lui    $s6,0xa440
1:  addiu   $t0,$ra,.Lhot-1b
.Lwarm_end_patch:
    addiu   $t1,$ra,.Lhot_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    .balign 32
.Lhot:
    /* The live record has no line in common with either data target. */
    mfc0    $s7,$28
    mfc0    $gp,$29
    move    $t0,$s0
    addiu   $t1,$s0,HVR_SAMPLE_BYTES
1:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,1b
     nop

    .macro edge from,to,offset
    ori     $a0,$zero,\from
    ori     $a1,$zero,\to
    bal     .Ledge
     nop
    beqz    $v0,.Lreturn
     nop
    sw      $t4,\offset+0($s0)
    sw      $t2,\offset+4($s0)
    sw      $t5,\offset+8($s0)
    sw      $t6,\offset+12($s0)
    sw      $t3,\offset+16($s0)
    sw      $t7,\offset+20($s0)
    .endm
    edge HVR_BEAM-4,HVR_BEAM-2,HVR_PRIME_EDGE

    /* Both visits first fetch the target and then touch the same other page
       through KSEG1. Only the final local cache invalidation differs. */
    cache   0x11,0($s1)
    lui     $t0,0x2000
    or      $t0,$s1,$t0
    mfc0    $t1,$9
    lw      $t2,0($s1)
.Lprime_patch:
    lw      $t3,HVR_OTHER_PAGE($t0)
    xor     $t4,$t2,$t3
    mfc0    $t5,$9
    sw      $t1,HVR_PRIME+0($s0)
    sw      $t5,HVR_PRIME+4($s0)
    sw      $t2,HVR_PRIME+8($s0)
    sw      $t3,HVR_PRIME+12($s0)
    bnezl   $s3,1f
     cache  0x11,0($s1)
1:  cache   0x05,0($s1)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,HVR_PRE_TAG($s0)
    ori     $t0,$zero,1
    sw      $t0,HVR_PROGRESS($s0)

    edge HVR_BEAM-2,HVR_BEAM,HVR_BEFORE_EDGE
    subu    $t0,$t7,$t4
    srl     $t0,$t0,1
    addu    $t0,$t0,$t4
    addu    $t0,$t0,$s2
    sw      $t0,HVR_GATE($s0)
.Lgate:
    mfc0    $t1,$9
    subu    $t1,$t1,$t0
    bltz    $t1,.Lgate
     nop
    .balign 32
.Ldemand:
    mfc0    $s2,$9
    lw      $s4,0($s1)
    xori    $s5,$s4,0xabcd
    mfc0    $fp,$9
    /* Save the demand stamps only after the following beam read. */
.Ltrain_branch_patch:
    ori     $a0,$zero,HVR_BEAM
    ori     $a1,$zero,HVR_BEAM+2
.Lafter_demand:
    bal     .Ledge
     nop
    sw      $s2,HVR_DEMAND+0($s0)
    sw      $fp,HVR_DEMAND+4($s0)
    sw      $s4,HVR_DEMAND+8($s0)
    sw      $s5,HVR_DEMAND+12($s0)
    addiu   $t0,$v0,2
    sw      $t0,HVR_PROGRESS($s0)
    beqz    $v0,.Lreturn
     nop
    sw      $t4,HVR_AFTER_EDGE+0($s0)
    sw      $t2,HVR_AFTER_EDGE+4($s0)
    sw      $t5,HVR_AFTER_EDGE+8($s0)
    sw      $t6,HVR_AFTER_EDGE+12($s0)
    sw      $t3,HVR_AFTER_EDGE+16($s0)
    sw      $t7,HVR_AFTER_EDGE+20($s0)
    cache   0x05,0($s1)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,HVR_POST_TAG($s0)
.Lreturn:
    mtc0    $s7,$28
    mtc0    $gp,$29
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    ld      $fp,72($sp)
    ld      $gp,80($sp)
    jr      $ra
     addiu  $sp,$sp,96

    /* Previous t2/t4/t5 and current t3/t6/t7 bracket the edge.
       For the after-edge visit this runs with the demand results in s regs. */
.Ledge:
    lui     $t1,0x28
    mfc0    $t0,$9
    mfc0    $t4,$9
    lw      $t2,16($s6)
    mfc0    $t5,$9
1:  mfc0    $t6,$9
    lw      $t3,16($s6)
    mfc0    $t7,$9
    andi    $t8,$t2,0x3ff
    xor     $t8,$t8,$a0
    andi    $t9,$t3,0x3ff
    xor     $t9,$t9,$a1
    or      $t8,$t8,$t9
    beqz    $t8,2f
     subu   $t9,$t7,$t0
    move    $t2,$t3
    move    $t4,$t6
    sltu    $t9,$t9,$t1
    bnez    $t9,1b
     move   $t5,$t7
    jr      $ra
     move   $v0,$zero
2:  jr      $ra
     ori    $v0,$zero,1
    .balign 32
.Lhot_end:
    /* The tail starts after the original LW and Count close.
       The operand offsets select the replacement prefix. */
.Ltrain:
.Ltrain_lw1:
    lw      $t0,HVR_OTHER_PAGE+4($s1)
    addu    $t1,$s4,$t0
.Ltrain_lw2:
    lw      $t0,0($s1)
    addu    $t1,$t1,$t0
.Ltrain_lw3:
    lw      $t0,HVR_OTHER_PAGE+4($s1)
    addu    $t1,$t1,$t0
.Ltrain_lw4:
    lw      $t0,0($s1)
    addu    $t1,$t1,$t0
    mfc0    $t2,$9
    sw      $t2,HVR_TRAIN_CLOSE($s0)
    sw      $t1,HVR_TRAIN_SUM($s0)
    b       .Lafter_demand
     ori    $a0,$zero,HVR_BEAM
    .balign 32
.Ltrain_end:
.Ltrain_gap:
    .rept HRP_GAP_NOPS
    nop
    .endr
    b       .Ltrain
     nop
    .balign 32
.Ltrain_gap_end:
    .org accu_horizontal_refill_image+HVR_CODE_BYTES
    .globl accu_horizontal_refill_patches
accu_horizontal_refill_patches:
    .word .Lprime_patch-accu_horizontal_refill_image
    .word .Lwarm_end_patch-accu_horizontal_refill_image
    .word .Ltrain_end-.Lhot_end
    .word .Ltrain_branch_patch-accu_horizontal_refill_image
    .word 0x10000000 | ((.Ltrain-.Ltrain_branch_patch-4)/4)
    .word .Ltrain_lw1-accu_horizontal_refill_image
    .word .Ltrain_lw2-accu_horizontal_refill_image
    .word .Ltrain_lw3-accu_horizontal_refill_image
    .word .Ltrain_lw4-accu_horizontal_refill_image
    .word .Ltrain_gap_end-.Lhot_end
    .word 0x10000000 | ((.Ltrain_gap-.Ltrain_branch_patch-4)/4)
    .set pop
