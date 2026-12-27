#include "sp_cpu_timing_layout.h"
#include "sp_narrow_load_layout.h"
#include "sp_store_phase_layout.h"

    .set noreorder
    .set noat
    .section .text.stp_call,"ax",@progbits
    .balign 8
    .globl stp_call
    .ent stp_call
stp_call:
    addiu $sp,$sp,-32
    sd    $ra,16($sp)
    lw    $t0,SCT_SAMPLE($a0)
    sw    $t0,24($sp)
    /* Seed HI/LO before the shared sampler acquires its BANK bracket.
       The optional MULTU has a register-only input and a distinct result. */
    mthi  $zero
    nop
    nop
    mtlo  $zero
    move  $a2,$a1
    jalr  $a2
     nop
    /* The copied sampler has already closed and saved its Count triplet. */
    lw    $t0,24($sp)
    mflo  $t1
    mfhi  $t2
    lui   $t3,0xa470
    lw    $t3,16($t3)
    mfc0  $t4,$9
    sw    $t1,STP_OBS_LO($t0)
    sw    $t2,STP_OBS_HI($t0)
    sw    $t3,STP_OBS_RI($t0)
    sw    $t4,STP_OBS_END($t0)
    ld    $ra,16($sp)
    jr    $ra
     addiu $sp,$sp,32
    .end stp_call

    .section .rodata.sp_store_phase,"a",@progbits
    .balign 32
    .macro stp_image name, reps
    .globl \name,\name\()_group,\name\()_return_slot
\name:
    lui   $t2,(STP_OP_A >> 16)
    ori   $t2,$t2,(STP_OP_A & 0xffff)
    lui   $t3,(STP_OP_B >> 16)
    ori   $t3,$t3,(STP_OP_B & 0xffff)
    lui   $t4,(STP_PRODUCT_LO >> 16)
    ori   $t4,$t4,(STP_PRODUCT_LO & 0xffff)
    lui   $t5,(STP_PRODUCT_HI >> 16)
    ori   $t5,$t5,(STP_PRODUCT_HI & 0xffff)
\name\()_group:
    .rept \reps
    nop                         /* Optional earlier MULTU. */
    nop                         /* Optional primary MULTU. */
    addiu $t6,$zero,0x331       /* Optional MFLO instead. */
    nop                         /* Optional SW of the low word. */
    addiu $t7,$zero,0x44b       /* Optional MFHI instead. */
    nop                         /* Optional SW of the high word. */
    .endr
    .if . - \name\()_group != 4 * STP_GROUP_WORDS * \reps
    .error "STP1 group size"
    .endif
    xor   $v0,$t4,$t5
    xori  $v0,$v0,STP_DRAIN_XOR
    xori  $v0,$v0,0x3711
    xori  $v0,$v0,0x3711
    jr    $ra
\name\()_return_slot:
     nop
    .org \name+STP_BODY_BYTES
    .endm

    stp_image stp_single,1
    stp_image stp_train,SNL_ITERATIONS

    .globl stp_patches
stp_patches:
    multu $t2,$t3
    mflo  $t4
    sw    $t4,0($a1)
    mfhi  $t5
    sw    $t5,4($a1)
