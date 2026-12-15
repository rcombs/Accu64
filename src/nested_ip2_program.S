#include "nested_ip2_layout.h"
#include "rdram_fixtures.h"

    .set noreorder
    .section .text.accu64.after_scopes.final.65.nested_ip2,"ax",@progbits
    .balign 32
    .globl accu_nested_ip2_code
accu_nested_ip2_code:

    .macro local_address reg, label
    lui     \reg,%hi(ACCU_SCRATCH_BASE + NBI_CODE_OFFSET + (\label - accu_nested_ip2_code))
    addiu   \reg,\reg,%lo(ACCU_SCRATCH_BASE + NBI_CODE_OFFSET + (\label - accu_nested_ip2_code))
    .endm

    /* Warm the entire measured image and the real exception-vector line.
       Only the scratch image and the two-word vector execute after release. */
    local_address $t0, accu_nested_ip2_code
    local_address $t1, accu_nested_ip2_end
1:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    lui     $t0,0x8000
    cache   0x14,0x180($t0)

    li      $a3,-1
    .globl accu_nested_ip2_seed
accu_nested_ip2_seed:
    lw      $t0,NBI_GUARD+1($a0)          /* Seed BD, Cause, EPC and BadVAddr. */
    .globl accu_nested_ip2_seed_return
accu_nested_ip2_seed_return:
    mfc0    $t0,$13
    mfc0    $t1,$14
    li      $a2,NBI_MARKER
    move    $a3,$zero
    sw      $t0,NBI_PRIOR_CAUSE($a0)
    sw      $t1,NBI_PRIOR_EPC($a0)
    lui     $v1,0xa430
    lui     $v0,0xa404
    li      $t3,1                      /* SP_STATUS clear HALT only */

    /* The Count wait has the same instructions for every SP starting PC. */
    mfc0    $t0,$9
    li      $t1,-32
    addiu   $t0,$t0,95
    and     $t0,$t0,$t1
2:
    mfc0    $a1,$9
    subu    $t1,$a1,$t0
    bltz    $t1,2b
     nop
    mfc0    $a1,$9
    sw      $t3,16($v0)
    mfc0    $v0,$9
    .rept 32
    nop
    .endr
    b       first_branch
     nop

    /* For a relative branch in a delay slot, the first target supplies
       the PC used by the inner branch. The wrong target covers an explicit
       BREAK, while the intended common target raises an AdES outside a
       delay slot. The inner delay instruction is at the first target. */
    .macro nested_branch first_target, landing
    blezl   $zero,\first_target
     .word  (0x58000000 | ((\landing - \first_target - 4) / 4))
    break   0x53
    nop
    .endm

    .balign 32
first_branch:
    nested_branch first_target, accu_nested_ip2_fault
    break   0x54
    nop
    break   0x54
    nop
first_target:
    sw      $a2,NBI_WITNESS($a0)
    break   0x55

    .balign 32
second_entry:
    .rept 64
    nop
    .endr
second_branch:
    nested_branch second_target, accu_nested_ip2_fault
    break   0x56
    nop
    break   0x56
    nop
second_target:
    ori     $a2,$a2,NBI_CHANGED
    break   0x57

    .balign 32
    .globl accu_nested_ip2_fault
accu_nested_ip2_fault:
    sd      $a2,NBI_GUARD+2($a0)         /* Aligned private guard, misaligned store. */
    break   0x58

    .balign 32
    .globl accu_nested_ip2_vector
accu_nested_ip2_vector:
    /* k1 is stamped in the real vector jump's delay slot. The two
       visitor sites occupy the same positions in every installed image. */
    bltz    $a3,seed_frame
     nop
    beqz    $a3,first_sample
     mfc0   $t0,$9
    .globl accu_nested_ip2_tap_second
accu_nested_ip2_tap_second:
    mfc0    $t1,$13
    b       record
     mfc0   $t2,$9
first_sample:
    .globl accu_nested_ip2_tap_first
accu_nested_ip2_tap_first:
    mfc0    $t1,$13
    b       record
     mfc0   $t2,$9

record:
    mfc0    $t3,$13
    mfc0    $t4,$14
    mfc0    $t5,$8
    mfc0    $t6,$12
    addiu   $k0,$a0,NBI_FRAME
    bnez    $a3,save
     nop
    sw      $a1,NBI_RELEASE_LO($a0)
    sw      $v0,NBI_RELEASE_HI($a0)
    b       frame
     nop
save:
    addiu   $k0,$k0,NBI_FRAME_BYTES
frame:
    sw      $k1,0($k0)
    sw      $t0,4($k0)
    sw      $t1,8($k0)
    sw      $t2,12($k0)
    sw      $t3,16($k0)
    sw      $t4,20($k0)
    sw      $t5,24($k0)
    sw      $t6,28($k0)
    sw      $a2,32($k0)

    bnez    $a3,finish
     li     $a3,1
    local_address $t0,second_entry
    b       resume
     nop
finish:
    local_address $t0,return_to_c
resume:
    mtc0    $t0,$14
    nop
    nop
    nop
    eret
     nop

seed_frame:
    mfc0    $t3,$13
    mfc0    $t4,$14
    mfc0    $t5,$8
    sw      $k1,NBI_SEED_FRAME($a0)
    sw      $t3,NBI_SEED_FRAME+4($a0)
    sw      $t4,NBI_SEED_FRAME+8($a0)
    sw      $t5,NBI_SEED_FRAME+12($a0)
    local_address $t0,accu_nested_ip2_seed_return
    b       resume
     nop

return_to_c:
    jr      $ra
     sw     $a3,NBI_RETURNED($a0)

    .globl accu_nested_ip2_mi_instruction
accu_nested_ip2_mi_instruction:
    lw      $t1,8($v1)

    .balign 32
    .globl accu_nested_ip2_end
accu_nested_ip2_end:
