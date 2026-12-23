#include "posted_irefill_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_pwi_runner, accu_pwi_runner_end, accu_pwi_slots, accu_pwi_stores, accu_pwi_body

    .macro pwi_tags offset
    li      $t9,CTR_RUNNER+CTR_JUMP_PRE_OFF
    tag     $t9,$t0,\offset
    addiu   $t9,$t9,32
    tag     $t9,$t0,\offset+4
    li      $t9,CTR_TARGET
    tag     $t9,$t0,\offset+8
    addiu   $t9,$t9,32
    tag     $t9,$t0,\offset+12
    addiu   $t9,$t9,32
    tag     $t9,$t0,\offset+16
    li      $t9,PWI_STACK
    tag     $t9,$t0,\offset+20,0x05
    li      $t9,PWI_DATA
    tag     $t9,$t0,\offset+24,0x05
    .endm

accu_pwi_runner:
    /* a0 is the trace, a1 the seed line, a2 the conflicting or sham fill,
       a3 the requested phase and bit 3 selects a dirty victim. */
    addiu   $sp,$sp,-16
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    lw      $s0,PWI_ORIGIN($a0)
    move    $s1,$sp
    li      $t9,CTR_RUNNER
    addiu   $t1,$t9,accu_pwi_runner_end-accu_pwi_runner
1:  cache   0x14,0($t9)
    addiu   $t9,$t9,32
    bne     $t9,$t1,1b
     nop
    li      $t9,CTR_TARGET
    cache   0x14,0($t9)
    cache   0x14,32($t9)
    cache   0x14,64($t9)
    cache   0x14,0($a2)
    li      $t9,CTR_RUNNER
    cache   0x14,0($t9)

    lw      $t2,0($a1)
    andi    $t0,$a3,PWI_DIRTY_FLAG
    beqz    $t0,2f
     andi   $a3,$a3,7
    li      $t2,PWI_DIRTY_WORD
    sw      $t2,0($a1)
2:  li      $t9,PWI_STACK
    lw      $t2,0($t9)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,PWI_TAGLO($a0)
    sw      $t1,PWI_TAGHI($a0)
    pwi_tags PWI_PRE_TAGS
    sync
    b       .Lpwi_anchor
     nop

    .org accu_pwi_runner+CTR_JUMP_PRE_OFF-4
.Lpwi_open:
    /* VR4300 UM §§4.9, 6.3.3: half-rate Count brackets the buffered
       stores. The live path has no SYNC or output stores. */
    pre_counts
accu_pwi_slots:
    .space 16,0
    lw      $t4,0($sp)
    nop
    .org accu_pwi_runner+PWI_JAL_OFF
    .word   0x0c000000 | (((CTR_TARGET + 16) >> 2) & 0x03ffffff)
     mfc0   $t3,$9

    .org accu_pwi_runner+CTR_FINISH_OFF
    move    $sp,$s1
    sw      $t0,PWI_STAMPS+0($a0)
    sw      $t1,PWI_STAMPS+4($a0)
    sw      $t2,PWI_STAMPS+8($a0)
    sw      $t5,PWI_STAMPS+12($a0)
    sw      $t6,PWI_STAMPS+16($a0)
    sw      $t7,PWI_STAMPS+20($a0)
    sw      $t3,PWI_SLOT($a0)
    sw      $v0,PWI_SLOT_NEXT($a0)
    sw      $t4,PWI_STACK_WORDS+0($a0)
    sw      $t9,PWI_STACK_WORDS+4($a0)
    sw      $ra,PWI_LINK($a0)
    pwi_tags PWI_POST_TAGS
    sync
    li      $t9,PWI_DATA | 0x20000000
    lw      $t0,0($t9)
    sw      $t0,PWI_OLD_DATA($a0)
    li      $t9,PWI_VICTIM | 0x20000000
    lw      $t0,0($t9)
    sw      $t0,PWI_OLD_VICTIM($a0)
    cache   0x15,0($a1)
    sync
    lw      $t0,PWI_TAGLO($a0)
    lw      $t1,PWI_TAGHI($a0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    addiu   $sp,$sp,16
    ori     $t0,$zero,1
    jr      $v1
     sw     $t0,PWI_DONE($a0)

    .org accu_pwi_runner+PWI_ANCHOR_OFF
.Lpwi_anchor:
    sru_refresh_poll
    sw      $v0,PWI_EDGE_LO($a0)
    sw      $t7,PWI_EDGE_HI($a0)
    beqz    $v1,.Lpwi_phase_setup
     sw     $v1,PWI_ANCHORED($a0)
    addiu   $t7,$t7,CTR_ANCHOR_AGE
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t7
    bltz    $t0,1b
     nop
    b       .Lpwi_phase_setup
     nop

    .balign 32,0
.Lpwi_phase_setup:
    li      $a1,PWI_DATA
    li      $a2,PWI_SINK
    li      $t8,PWI_VALUE
    li      $v0,PWI_STACK
    li      $t9,CTR_RUNNER
    addiu   $t9,$t9,.Lpwi_pad-accu_pwi_runner+20
    move    $v1,$ra
    accu_count_phase_jump $s0

    .balign 32,0
.Lpwi_pad:
    .rept 5
    nop
    .endr
    b       .Lpwi_open
     move   $sp,$v0

    .balign 32,0
accu_pwi_runner_end:

accu_pwi_body:
    .org accu_pwi_body+16
    mfc0    $v0,$9              /* The next clock resolves the JAL slot's Count half. */
    lw      $t9,4($sp)
    nop
    sw      $t8,0($a1)
    /* At the successor, a demand fill must obtain the full 32-byte line
       (§§4.6.3, 11.3.3). The first Count read is at successor byte +4. */
    .org accu_pwi_body+32
    nop
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    .word   0x08000000 | (((CTR_RUNNER + CTR_FINISH_OFF) >> 2) & 0x03ffffff)
     nop
    .org accu_pwi_body+PWI_BODY_BYTES

accu_pwi_stores:
    sw      $t8,0($a2)
    sw      $t8,4($a2)
    sw      $t8,8($a2)
    sw      $t8,12($a2)
    .set pop
