#include "sp_sustained_mixed_layout.h"
#include "cpu/count_phase_gate.inc"

    .set noreorder
    .set noat
    .section .rodata.sp_sustained_mixed,"a",@progbits
    .balign 32
    .globl smx_runner,smx_launch,smx_return

smx_runner:
    /* Warm the complete cached sampler. The body keeps the first
       Count triplet in registers. No stack or RDRAM data access
       lies between the two hot triplets. VR4300 UM §6.3.3. */
    sd    $ra,SMX_SAVE($a0)
    sd    $s0,SMX_SAVE+8($a0)
    sd    $s1,SMX_SAVE+16($a0)
    sd    $s2,SMX_SAVE+24($a0)
    sd    $s3,SMX_SAVE+32($a0)
    sd    $s4,SMX_SAVE+40($a0)
    sd    $s5,SMX_SAVE+48($a0)
    sd    $s6,SMX_SAVE+56($a0)
    sd    $s7,SMX_SAVE+64($a0)
    move  $s0,$a0
    lw    $s1,SMX_ORIGIN($s0)
    lw    $s2,SMX_PHASE($s0)
    lw    $s3,SMX_GATE($s0)
    lw    $a0,SMX_GROUPS($s0)
    li    $a1,SMX_DATA
    li    $s4,SMX_TARGET
    li    $t2,SMX_RUNNER
    addiu $t3,$t2,SCT_RUNNER_BYTES
1:  cache 0x14,0($t2)
    addiu $t2,$t2,32
    bne   $t2,$t3,1b
     nop
    move  $t2,$s0
    addiu $t3,$s0,SMX_LIVE_BYTES
1:  lw    $zero,0($t2)
    addiu $t2,$t2,16
    bne   $t2,$t3,1b
     nop
    mthi  $zero
    nop
    nop
    mtlo  $zero
1:  mfc0  $t0,$9
    subu  $t0,$t0,$s3
    bltz  $t0,1b
     nop
    move  $a3,$s2
    li    $t9,SMX_RUNNER
    addiu $t9,$t9,.Lpad-smx_runner+20
    accu_count_phase_jump $s1
.Lpad:
    .space 20,0
    b     .Lopen
     nop
.Lopen:
    mfc0  $t0,$9
    nop
    nop
    mfc0  $t1,$9
    nop
    nop
    nop
    nop
    mfc0  $a2,$9
    nop
    nop
smx_launch:
    jalr  $s4
     nop
smx_return:
    mfc0  $t8,$9
    nop
    nop
    mfc0  $t9,$9
    nop
    nop
    mfc0  $a3,$9
    sw    $t0,SMX_OPEN($s0)
    sw    $t1,SMX_OPEN+4($s0)
    sw    $a2,SMX_OPEN+8($s0)
    sw    $t8,SMX_CLOSE($s0)
    sw    $t9,SMX_CLOSE+4($s0)
    sw    $a3,SMX_CLOSE+8($s0)
    sw    $s5,SMX_LAND($s0)
    sw    $s6,SMX_TERMINAL($s0)
    sw    $s7,SMX_DRAIN($s0)
    sw    $v0,SMX_TRIPS($s0)
    sw    $v1,SMX_MISMATCH($s0)
    mflo  $t2
    mfhi  $t3
    sw    $t2,SMX_RESULT_LO($s0)
    sw    $t3,SMX_RESULT_HI($s0)
    ori   $t2,$zero,1
    sw    $t2,SMX_DONE($s0)
    ld    $ra,SMX_SAVE($s0)
    ld    $s1,SMX_SAVE+16($s0)
    ld    $s2,SMX_SAVE+24($s0)
    ld    $s3,SMX_SAVE+32($s0)
    ld    $s4,SMX_SAVE+40($s0)
    ld    $s5,SMX_SAVE+48($s0)
    ld    $s6,SMX_SAVE+56($s0)
    ld    $s7,SMX_SAVE+64($s0)
    jr    $ra
     ld   $s0,SMX_SAVE+8($s0)
    .org smx_runner+SCT_RUNNER_BYTES

    .balign 32
    .globl smx_prefix,smx_group,smx_tail,smx_tail_end,smx_alternate
    .globl smx_load,smx_product,smx_lo,smx_hi,smx_count,smx_store,smx_branch,smx_delay
smx_prefix:
    mfc0  $s5,$9
    li    $t2,SMX_A
    li    $t3,SMX_B
    li    $t4,SMX_LO
    li    $t5,SMX_HI
    move  $v0,$zero
    move  $v1,$zero
    .org smx_prefix+SMX_PREFIX
smx_group:
smx_load:
    move  $t6,$t2
    move  $t7,$t3
smx_product:
    or    $zero,$t2,$t3
    xor   $t6,$t6,$t2
    xor   $t7,$t7,$t3
    or    $v1,$v1,$t6
    or    $v1,$v1,$t7
smx_lo:
    move  $t8,$t4
smx_hi:
    move  $t9,$t5
    xor   $t8,$t8,$t4
    xor   $t9,$t9,$t5
    sll   $t8,$t8,0
    sll   $t9,$t9,0
    or    $v1,$v1,$t8
    or    $v1,$v1,$t9
    nop
    nop
    addiu $a0,$a0,-1
smx_count:
    addiu $v0,$v0,1
smx_store:
    nop
    nop
    nop
smx_branch:
    bnez  $a0,smx_group
smx_delay:
     nop
    .if . - smx_group != SMX_GROUP
    .error "SMX1 group size"
    .endif

smx_tail:
    mfc0  $s6,$9
    .rept 8
    nop
    .endr
    mfc0  $s7,$9
    jr    $ra
     nop
    .org smx_tail+SMX_TAIL
smx_tail_end:

smx_alternate:
    lw    $t6,0($a1)
    lw    $t7,4($a1)
    multu $t2,$t3
    mflo  $t8
    mfhi  $t9
    sw    $t4,8($a1)
    sw    $t5,12($a1)
    bnez  $a0,1f
     nop
1:
