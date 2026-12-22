#include "jr_sc_ip2_layout.h"
#include "rdram_fixtures.h"

    .set noreorder
    .section .text.accu64.after_scopes.final.66.jr_sc_ip2,"ax",@progbits
    .balign 32
    .globl accu_jsi_code
accu_jsi_code:
    .macro address reg,label
    lui     \reg,%hi(ACCU_SCRATCH_BASE + JSI_CODE_OFFSET + (\label - accu_jsi_code))
    addiu   \reg,\reg,%lo(ACCU_SCRATCH_BASE + JSI_CODE_OFFSET + (\label - accu_jsi_code))
    .endm
    /* a0: live state, a1: demand address, a2: EXL / reserve flags. */
    address $t0,accu_jsi_code
    .globl accu_jsi_warm_limit
accu_jsi_warm_limit:
    address $t1,accu_jsi_end
1:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    lui     $t0,0x8000
    cache   0x14,0($t0)
    cache   0x14,0x80($t0)
    cache   0x14,0x180($t0)

    /* Seed LLBit and record SC success. Storing the word back leaves
     * LLBit set, even across BREAK. See the consecutive SC test (#1644). */
    ll      $t0,JSI_MEMORY($a0)
    sc      $t0,JSI_MEMORY($a0)
    sw      $t0,JSI_SEED_SC($a0)
    lui     $v1,0xa430
    li      $a3,JSI_STORE_VALUE
    li      $v0,-1
    .globl accu_jsi_seed
accu_jsi_seed:
    break   0x51
    b       return_to_c
     nop

    .globl accu_jsi_phase_start
accu_jsi_phase_start:
    mfc0    $t0,$12
    mfc0    $t1,$10
    mfc0    $t2,$14
    sw      $t0,JSI_PRE_STATUS($a0)
    sw      $t1,JSI_PRE_HI($a0)
    sw      $t2,JSI_PRE_EPC($a0)

    lui     $v0,0xa404
    li      $t3,1
    address $t8,landed
    andi    $t9,$a2,2
    mfc0    $t0,$9
    li      $t1,-32
    addiu   $t0,$t0,95
    and     $t0,$t0,$t1
2:
    mfc0    $t2,$9
    subu    $t1,$t2,$t0
    bltz    $t1,2b
     nop
    mfc0    $t2,$9
    sw      $t3,16($v0)
    mfc0    $t3,$9
    sw      $t2,JSI_RELEASE($a0)
    sw      $t3,JSI_RELEASE+4($a0)
    move    $v0,$zero
    .rept 32
    nop
    .endr

    mfc0    $t0,$9
    .globl accu_jsi_pre
accu_jsi_pre:
    mfc0    $t1,$13
    nop
    mfc0    $t2,$9
    sw      $t0,JSI_PRE($a0)
    sw      $t1,JSI_PRE+4($a0)
    sw      $t2,JSI_PRE+8($a0)
    .globl accu_jsi_late_slots
accu_jsi_late_slots:
    .rept 24
    nop
    .endr
    beqz    $t9,issue
     nop
    ll      $t0,JSI_MEMORY($a0)
issue:
    mfc0    $t0,$9
    .globl accu_jsi_branch
accu_jsi_branch:
    jr      $t8
     sc     $a3,0($a1)
    break   0x52

landed:
    sw      $t0,JSI_ISSUE($a0)
    sw      $a3,JSI_FRAME+36($a0)
    li      $t1,1
    b       return_to_c
     sw     $t1,JSI_LANDED($a0)

    .globl accu_jsi_refill
accu_jsi_refill:
    b       vector
     li     $k0,1
    .globl accu_jsi_extended
accu_jsi_extended:
    b       vector
     li     $k0,2
    .globl accu_jsi_general
accu_jsi_general:
    b       vector
     li     $k0,3
vector:
    bltz    $v0,seed_frame
     nop
    mfc0    $t3,$9
    .globl accu_jsi_post
accu_jsi_post:
    mfc0    $t4,$13
    nop
    mfc0    $t5,$9
    sw      $t0,JSI_ISSUE($a0)
    sw      $k1,JSI_FRAME($a0)
    sw      $t3,JSI_FRAME+4($a0)
    sw      $t4,JSI_FRAME+8($a0)
    sw      $t5,JSI_FRAME+12($a0)
    mfc0    $t0,$13
    mfc0    $t1,$14
    mfc0    $t2,$8
    mfc0    $t3,$12
    mfc0    $t4,$10
    sw      $t0,JSI_FRAME+16($a0)
    sw      $t1,JSI_FRAME+20($a0)
    sw      $t2,JSI_FRAME+24($a0)
    sw      $t3,JSI_FRAME+28($a0)
    sw      $t4,JSI_FRAME+32($a0)
    sw      $a3,JSI_FRAME+36($a0)
    sw      $k0,JSI_FRAME+40($a0)
    address $t0,return_to_c
    .globl accu_jsi_frame_exit
accu_jsi_frame_exit:
    b       eret_to
     nop

seed_frame:
    mfc0    $t0,$13
    mfc0    $t1,$14
    mfc0    $t2,$10
    sw      $k1,JSI_SEED($a0)
    sw      $t0,JSI_SEED+4($a0)
    sw      $t1,JSI_SEED+8($a0)
    sw      $t2,JSI_SEED+12($a0)
    address $t0,accu_jsi_phase_start
    andi    $t1,$a2,1
    /* ERET clears LLBit. The EXL-retaining fault arms jump directly
     * into the probe with LLBit still set. Both mapped controls use
     * ERET, and only MAPPED_RESERVED issues a fresh LL before JR. */
    beqz    $t1,eret_to
     nop
    jr      $t0
     nop

eret_to:
    mtc0    $t0,$14
    nop
    nop
    nop
    eret
     nop

return_to_c:
    mfc0    $t0,$12
    li      $t1,1
    sw      $t0,JSI_FINAL_SR($a0)
    jr      $ra
     sw     $t1,JSI_RETURNED($a0)

    .globl accu_jsi_mi_pre
accu_jsi_mi_pre:
    lw      $t1,8($v1)
    .globl accu_jsi_mi_post
accu_jsi_mi_post:
    lw      $t4,8($v1)

    .balign 32
    .globl accu_jsi_end
accu_jsi_end:

    /* Used only by the paired scope. The unpatched image above keeps
       the original seed, vector and timing instructions. */
    .globl accu_jsi_close_frame, accu_jsi_extended_end
accu_jsi_close_frame:
    mfc0    $t3,$9
    sw      $t3,JSI_FRAME_CLOSE($a0)
    b       eret_to
     nop
    .balign 32
accu_jsi_extended_end:

    .globl accu_jsi_extended_limit, accu_jsi_late_state, accu_jsi_late_state_end
accu_jsi_extended_limit:
    address $t1,accu_jsi_extended_end
accu_jsi_late_state:
    mfc0    $t0,$9
    mfc0    $t1,$13
    mfc0    $t2,$12
    mfc0    $t3,$14
    mfc0    $t4,$9
    sw      $t0,JSI_LATE_PRE($a0)
    sw      $t1,JSI_LATE_PRE+4($a0)
    sw      $t2,JSI_LATE_PRE+8($a0)
    sw      $t3,JSI_LATE_PRE+12($a0)
    sw      $t4,JSI_LATE_PRE+16($a0)
accu_jsi_late_state_end:

#include "nested_likely_lld_program.inc"
