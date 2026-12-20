#include "rdp_mixed_refills_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.144.rdp_mixed_refills_image,"a",@progbits
    .balign 32
    .globl accu_rdp_mixed_refills_image, accu_rdp_mixed_refills_image_end
    .globl accu_rdp_mixed_refills_lw, accu_rdp_mixed_refills_call

accu_rdp_mixed_refills_image:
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
    bgezal  $zero,.Lpc
     move   $s0,$a0
.Lpc:
    /* Keep the chosen age in a register through the END offer. */
    lw      $a3,MIX_AGE($s0)
    move    $s3,$ra
    addiu   $t0,$ra,.Lhot-.Lpc
    addiu   $t1,$ra,.Lhot_end-.Lpc
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop

    .macro gate count
1:  mfc0    $t0,$9
    subu    $t1,$t0,\count
    bltz    $t1,1b
     nop
    .endm

    .macro tag op, address, slot
    cache   \op,0(\address)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,\slot($a0)
    .endm

    .macro snapshot ptr
    lui     $t9,0xa410
    lui     $t8,0xa430
    lui     $t7,0xa440
    mfc0    $t0,$9
    lw      $t1,8($t9)
    mfc0    $t2,$9
    mfc0    $t3,$9
    lw      $t4,8($t8)
    mfc0    $t5,$9
    lw      $t6,16($t7)
    lw      $t7,12($t9)
    mfc0    $t8,$9
    sw      $t0,IFC_CURRENT_LO(\ptr)
    sw      $t1,IFC_CURRENT(\ptr)
    sw      $t2,IFC_CURRENT_HI(\ptr)
    sw      $t3,IFC_MI_LO(\ptr)
    sw      $t4,IFC_MI(\ptr)
    sw      $t5,IFC_MI_HI(\ptr)
    sw      $t6,IFC_BEAM(\ptr)
    sw      $t7,IFC_STATUS(\ptr)
    sw      $t8,IFC_CLOSE(\ptr)
    .endm

    .balign 32
.Lhot:
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,MIX_SAVED_LO($s0)
    sw      $t1,MIX_SAVED_HI($s0)
    lw      $s4,MIX_I_SEED($s0)
    lw      $s5,MIX_D_SEED($s0)
    lw      $s6,MIX_DIRTY($s0)
    li      $gp,IF_MARK
    ori     $s7,$zero,MIX_ITERATIONS
    addiu   $a0,$s0,MIX_TAGS
.Lprime:
    cache   0x14,0($s4)
    lw      $t1,0($s5)
    beqz    $s6,1f
     nop
    sw      $gp,4($s5)
1:  tag     0x04,$s4,0
    tag     0x05,$s5,4
    addiu   $s4,$s4,32
    addiu   $s5,$s5,16
    addiu   $s7,$s7,-1
    bnez    $s7,.Lprime
     addiu  $a0,$a0,MIX_TAG_BYTES

    lui     $fp,0xa440
    mfc0    $a2,$9
    lw      $t2,16($fp)
    move    $t9,$a2
    li      $gp,IF_LIMIT
.Lline:
    mfc0    $t0,$9
    lw      $t3,16($fp)
    mfc0    $t1,$9
    andi    $t4,$t2,0x3fe
    xori    $t4,$t4,PRESS_BEAM-2
    andi    $t5,$t3,0x3fe
    xori    $t5,$t5,PRESS_BEAM
    or      $t4,$t4,$t5
    beqz    $t4,.Lbeam
     subu   $t4,$t1,$a2
    sltu    $t4,$t4,$gp
    beqz    $t4,.Lreturn
     move   $t2,$t3
    b       .Lline
     move   $t9,$t0
.Lbeam:
    sw      $t2,MIX_EDGE($s0)
    sw      $t3,MIX_EDGE+4($s0)
    sw      $t9,MIX_EDGE+8($s0)
    sw      $t1,MIX_EDGE+12($s0)
    lui     $t9,0xa410
    lw      $t2,MIX_START($s0)
    lw      $t3,MIX_END($s0)
    addiu   $a1,$t1,PRESS_LAUNCH
    sw      $t2,0($t9)
    sync
    gate    $a1
    mfc0    $t0,$9
    sw      $t3,4($t9)
    sync
    mfc0    $t1,$9
    sw      $t0,MIX_OFFER($s0)
    sw      $t1,MIX_OFFER+4($s0)
    move    $t2,$a3
    addu    $gp,$t1,$t2
    addiu   $a1,$gp,-512
    gate    $a1
    lui     $t9,0xa430
    lw      $t0,8($t9)
    sw      $t0,MIX_ACK_BEFORE($s0)
    lw      $t0,MIX_ACK_MASK($s0)
    sw      $t0,0($t9)
    sync
    addiu   $a1,$gp,-384
    gate    $a1
    addiu   $a0,$s0,MIX_BEFORE
    sw      $a1,IFC_GATE($a0)
    snapshot $a0

    lw      $t0,MIX_SPACING($s0)
    addiu   $s1,$s3,.Lcall-.Lpc
    beqz    $t0,1f
     addiu  $s2,$s3,.Lpad_after-.Lpc
    addiu   $s1,$s3,.Lpad_before-.Lpc
    addiu   $s2,$s3,.Lstep-.Lpc
1:  lw      $s4,MIX_I($s0)
    lw      $s5,MIX_D($s0)
    move    $s6,$zero
    move    $v0,$zero
    ori     $s7,$zero,MIX_ITERATIONS
    gate    $gp
    mfc0    $a2,$9
.Lwork:
accu_rdp_mixed_refills_lw:
    lw      $t0,0($s5)
    jr      $s1
     addu   $s6,$s6,$t0
.Lpad_before:
    .rept MIX_PAD_NOPS
    nop
    .endr
    b       .Lcall
     nop
.Lcall:
accu_rdp_mixed_refills_call:
    jalr    $s4
     nop
    jr      $s2
     nop
.Lpad_after:
    .rept MIX_PAD_NOPS
    nop
    .endr
    b       .Lstep
     nop
.Lstep:
    addiu   $s4,$s4,32
    addiu   $s7,$s7,-1
    bnez    $s7,.Lwork
     addiu  $s5,$s5,16
    mfc0    $a3,$9

    addiu   $a0,$s0,MIX_AFTER
    snapshot $a0
    sw      $a3,IFC_GATE($a0)
    sw      $a2,MIX_OPEN($s0)
    sw      $a3,MIX_CLOSE($s0)
    sw      $v0,MIX_STEPS($s0)
    sw      $s6,MIX_SUM($s0)

    lw      $s4,MIX_I($s0)
    lw      $s5,MIX_D($s0)
    ori     $s7,$zero,MIX_ITERATIONS
    addiu   $a0,$s0,MIX_TAGS
.Lcheck:
    tag     0x04,$s4,8
    tag     0x05,$s5,12
    addiu   $s4,$s4,32
    addiu   $s5,$s5,16
    addiu   $s7,$s7,-1
    bnez    $s7,.Lcheck
     addiu  $a0,$a0,MIX_TAG_BYTES
.Lreturn:
    lw      $t0,MIX_SAVED_LO($s0)
    lw      $t1,MIX_SAVED_HI($s0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    nop
    nop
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
    .balign 32
.Lhot_end:
accu_rdp_mixed_refills_image_end:
    .size accu_rdp_mixed_refills_image,.-accu_rdp_mixed_refills_image
    .balign 32
    .globl accu_rdp_mixed_refills_target
accu_rdp_mixed_refills_target:
    addiu   $v0,$v0,1
    jr      $ra
     nop
    .space 32-(.-accu_rdp_mixed_refills_target)
    .set pop
