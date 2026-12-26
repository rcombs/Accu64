#include "posted_refill_history_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .section .rodata.posted_refill_history,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl pph_runner, pph_runner_end, pph_settle, pph_post_slots, pph_launch
    .globl pph_first, pph_final, pph_jump_pair, pph_posts
    .globl pph_dwell_branch, pph_dwell_jump, pph_dwell_slot, pph_launch_marker
    .globl pph_warm_bound, pph_invalidate_entry, pph_invalidate_final
    .globl pph_redirect_pair, pph_finish, pph_restore, pph_admission_stamp
    .globl pph_single_first, pph_single_slot, pph_hot_stores

    .macro pph_tag op, addr, offset
    li      $t9,\addr
    cache   \op,0($t9)
    nop
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,\offset($s0)
    .endm

    .macro pph_tags offset
    pph_tag 0x04, PDF_FIRST,    \offset
    pph_tag 0x04, PDF_FIRST+32, \offset+4
    pph_tag 0x04, PDF_FINAL,    \offset+8
    pph_tag 0x05, PDF_DEMAND,   \offset+12
    pph_tag 0x05, PPH_LINE,     \offset+16
    .endm

    .macro pph_backing addr, offset
    li      $t9,\addr|0x20000000
    lw      $t0,0($t9)
    sw      $t0,PPH_BACKING+\offset($s0)
    .endm

pph_runner:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,56($sp)
    sw      $t1,60($sp)
    move    $s0,$a0
    move    $s1,$a1
    move    $s2,$a2
    lw      $s3,PPH_ORIGIN($s0)
    move    $s4,$sp
    move    $s5,$a3
    li      $s6,PPH_LINE

    /* Finish setup and warm the exact scratch image before acquiring
       the BANK edge. The measured path keeps all samples in registers. */
    li      $t9,PDF_CODE
pph_warm_bound:
    addiu   $t1,$t9,pph_runner_end-pph_runner
1:  cache   0x14,0($t9)
    addiu   $t9,$t9,32
    bne     $t9,$t1,1b
     nop

    li      $t9,PDF_VICTIM
    lw      $t0,0($t9)
    li      $t0,PDF_DIRTY
    sw      $t0,0($t9)
    andi    $t0,$s1,PPH_REPLACE
    beqz    $t0,2f
     move   $t9,$s6
    li      $t9,PPH_VICTIM
    lw      $t0,0($t9)
    li      $t0,PPH_OLD
    b       .Ltags
     sw     $t0,0($t9)
2:  lw      $t0,0($t9)
.Ltags:
    sync
    li      $t9,PDF_FIRST
    cache   0x14,0($t9)
    cache   0x14,32($t9)
pph_invalidate_entry:
    cache   0x10,0($t9)
    cache   0x10,32($t9)
    li      $t9,PDF_FINAL
    cache   0x14,0($t9)
pph_invalidate_final:
    cache   0x10,0($t9)
    pph_tags PPH_PRE_TAGS
    sru_refresh_poll 4096
    sw      $v0,PPH_EDGE($s0)
    sw      $t7,PPH_EDGE+4($s0)
    beqz    $v1,pph_restore
     addu   $s2,$s2,$t7
    sw      $s2,PPH_GATE($s0)
    sync
    li      $t9,PDF_PRIME_FIRST
    lw      $k0,0($t9)
    li      $t9,PDF_PRIME_FINAL
    lw      $k1,0($t9)
    andi    $t0,$s1,PPH_CONFLICT
    beqz    $t0,.Lsink_prime
     nop
    li      $t9,PPH_OTHER_PRIME
    b       .Lprime
     nop
.Lsink_prime:
    li      $t9,PDF_PRIME_POST
.Lprime:
    lw      $v0,0($t9)
    li      $a1,(PDF_SINK+4)|0x20000000
    li      $a2,PDF_DEMAND
    li      $t8,PDF_STORED
    move    $a3,$s5
7:  mfc0    $t0,$9
    subu    $t0,$t0,$s2
    bltz    $t0,7b
     nop
    li      $t9,PDF_CODE
    addiu   $t9,$t9,.Lpad-pph_runner+20
    accu_count_phase_jump $s3
.Lpad:
    .space 20,0
    b       .Lprefix
     move   $sp,$a2

    .balign 32
.Lprefix:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    sw      $t8,0($s6)
pph_hot_stores:
    sw      $t8,4($s6)
    sw      $t8,8($s6)
    /* The final two SWs share a doubleword. Stamp after its first
       store has issued, five clocks before the direct jump's slot.
       Count runs at half rate (VR4300 UM §6.3.3). */
    mfc0    $t4,$9
    sw      $t8,12($s6)
pph_dwell_branch:
    bne     $zero,$zero,pph_restore
     addiu  $t9,$zero,1
pph_settle:
    .rept PPH_SETTLE
    addu    $zero,$zero,$zero
    .endr
pph_dwell_jump:
    .word   0x08000000 | (((PDF_CODE+pph_launch-pph_runner) >> 2) & 0x03ffffff)
     mfc0   $a0,$9

    .balign 32
pph_launch:
    addu    $zero,$zero,$zero
    addu    $zero,$zero,$zero
pph_post_slots:
    nop
    nop
pph_redirect_pair:
    .word   0x08000000 | (((PDF_FIRST+24) >> 2) & 0x03ffffff)
     addiu  $t9,$t9,1

    .balign 32
pph_finish:
    move    $sp,$s4
    sw      $t0,PPH_COUNTS($s0)
    sw      $t1,PPH_COUNTS+4($s0)
    sw      $t2,PPH_COUNTS+8($s0)
    sw      $t5,PPH_COUNTS+12($s0)
    sw      $t6,PPH_COUNTS+16($s0)
    sw      $t7,PPH_COUNTS+20($s0)
    sw      $t4,PPH_NEAR($s0)
    sw      $a0,PPH_LAUNCH($s0)
    sw      $t3,PPH_SLOT($s0)
    sw      $t9,PPH_MARKER($s0)
    sw      $k0,PPH_PRIMES($s0)
    sw      $k1,PPH_PRIMES+4($s0)
    sw      $v0,PPH_PRIMES+8($s0)
    lui     $t1,0xa470
    lw      $t0,16($t1)
    sw      $t0,PPH_RI_CLOSE($s0)
    pph_tags PPH_POST_TAGS
    pph_backing PDF_DEMAND, 0
    pph_backing PDF_VICTIM, 4
    pph_backing PPH_LINE, 8
    pph_backing PPH_VICTIM, 12
    li      $t9,PDF_DEMAND
    cache   0x15,0($t9)
    cache   0x15,0($s6)
    sync
    ori     $t0,$zero,1
    sw      $t0,PPH_DONE($s0)
    sw      $s1,PPH_NEAR_SLOT($s0)
    sw      $s2,PPH_ADMISSION($s0)
pph_restore:
    lw      $t0,56($sp)
    lw      $t1,60($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .balign 32
pph_runner_end:

pph_first:
    .org pph_first+24
    addiu   $t9,$t9,2
    sw      $t8,0($sp)
    .word   0x08000000 | ((PDF_FINAL >> 2) & 0x03ffffff)
     mfc0   $t3,$9
    .org pph_first+64

pph_final:
    addiu   $t9,$t9,4
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    .word   0x08000000 | (((PDF_CODE+pph_finish-pph_runner) >> 2) & 0x03ffffff)
     mfc0   $t7,$9

pph_jump_pair:
    .word   0x08000000 | (((PDF_CODE+pph_launch-pph_runner) >> 2) & 0x03ffffff)
     mfc0   $a0,$9
pph_posts:
    sw      $t8,0($a1)
    sw      $t8,4($a1)
pph_dwell_slot:
    mfc0    $s1,$9
pph_launch_marker:
    addiu   $t9,$zero,1
pph_admission_stamp:
    mfc0    $s2,$9

    .balign 32
pph_single_first:
    .org pph_single_first+24
    /* Only the first line can miss. The follower is warmed in both
       cases and supplies two more half-rate Count samples (§6.3.3). */
    mfc0    $t5,$9
    addiu   $t9,$t9,7
    nop
    mfc0    $t6,$9
    nop
    .word   0x08000000 | (((PDF_CODE+pph_finish-pph_runner) >> 2) & 0x03ffffff)
     mfc0   $t7,$9
    .org pph_single_first+64
pph_single_slot:
    mfc0    $t3,$9
    .set pop
