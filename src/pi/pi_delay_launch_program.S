#include "pi_delay_launch_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .section .rodata.pi_delay_launch,"a",@progbits
    .balign 32
    .set noreorder
    .set noat
    .globl pdl_image, pdl_open, pdl_branch, pdl_store, pdl_target, pdl_aligned, pdl_poll

pdl_image:
    /* a0 = trace, a1 = guarded Count origin, a2 = invalidate address, a3 = phase. */
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    move    $s0,$a0
    move    $s1,$a1
    lui     $s3,0xa460
    ori     $s4,$zero,PDL_BYTES-1
    li      $t0,PDL_CODE
    addiu   $t1,$t0,PDL_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    cache   0x10,0($a2)
    lui     $a2,%hi(PDL_CODE+pdl_target-pdl_image)
    addiu   $a2,$a2,%lo(PDL_CODE+pdl_target-pdl_image)
    cache   0x04,0($a2)
    nop
    nop
    mfc0    $t0,$28
    mfc0    $t1,$13
    sw      $t0,PDL_TAGS($s0)
    sw      $t1,PDL_CAUSE_START($s0)

    /* Acquire a fresh rising BANK bracket in the final warmed image. */
    sru_refresh_poll
    beqz    $v1,.Lreturn
     nop
    sw      $v0,PDL_EDGE($s0)
    sw      $t7,PDL_EDGE+4($s0)
    lw      $t0,16($t9)
    addiu   $s5,$t7,PDL_AGE
    sw      $s5,PDL_GATE($s0)
    sw      $t0,PDL_RI($s0)

    /* The instruction row and DMA row belong to different 2 MiB devices.
       Uncached reads prime both without changing the target I-cache tag. */
    li      $t9,PDL_CODE|0x20000000
    lw      $k0,0($t9)
    li      $t9,PDL_DEST|0xa0000000
    lw      $k1,0($t9)
    move    $s6,$zero
    move    $s7,$zero
    move    $v1,$zero
1:  mfc0    $t0,$9
    subu    $t0,$t0,$s5
    bltz    $t0,1b
     nop
    lui     $t9,%hi(PDL_CODE+.Lrunway-pdl_image+20)
    addiu   $t9,$t9,%lo(PDL_CODE+.Lrunway-pdl_image+20)
    accu_count_phase_jump $s1
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lprefix
     nop

    .balign 32
    /* The two extra stamps resolve the opening Count half (VR4300 §6.3.3). */
.Lprefix:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
pdl_open:
    mfc0    $t2,$9
    nop
    nop
    nop
    nop
pdl_branch:
    .word 0x08000000 | (((PDL_CODE+pdl_target-pdl_image+24) >> 2) & 0x03ffffff)
pdl_store:
     sw     $s4,12($s3)
    nop
pdl_target:
    .org pdl_target+24
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    .word 0x08000000 | (((PDL_CODE+pdl_poll-pdl_image) >> 2) & 0x03ffffff)
     nop
    .org pdl_target+64

pdl_poll:
    addiu   $s2,$t2,PDL_WAIT
    /* Cause.IP2 records the held indication without MMIO in the loop.
       Keep both Count brackets until the first pending sample. */
.Lpoll:
    mfc0    $a0,$9
    mfc0    $a1,$13
    nop
    mfc0    $a2,$9
    andi    $t3,$a1,0x400
    bnez    $t3,.Lfinish
     subu   $t4,$a2,$s2
    move    $s6,$a0
    move    $s7,$a2
    bltz    $t4,.Lpoll
     addiu  $v1,$v1,1

.Lfinish:
    sw      $t0,PDL_STAMPS($s0)
    sw      $t1,PDL_STAMPS+4($s0)
    sw      $t2,PDL_STAMPS+8($s0)
    sw      $t5,PDL_STAMPS+12($s0)
    sw      $t6,PDL_STAMPS+16($s0)
    sw      $t7,PDL_STAMPS+20($s0)
    sw      $s6,PDL_CLEAR($s0)
    sw      $s7,PDL_CLEAR+4($s0)
    sw      $a0,PDL_TERMINAL($s0)
    sw      $a2,PDL_TERMINAL+4($s0)
    sw      $a1,PDL_CAUSE_END($s0)
    sw      $v1,PDL_SEEN_CLEAR($s0)
    sw      $k0,PDL_PRIMES($s0)
    sw      $k1,PDL_PRIMES+4($s0)
    lui     $t9,0xa470
    lw      $t0,16($t9)
    sw      $t0,PDL_RI+4($s0)
    lui     $t9,0xa430
    lw      $t0,8($t9)
    lw      $t1,16($s3)
    sw      $t0,PDL_MI($s0)
    sw      $t1,PDL_PI($s0)
    ori     $t2,$zero,2
    sw      $t2,16($s3)
    sync
    lw      $t0,8($t9)
    lw      $t1,16($s3)
    mfc0    $t2,$13
    sw      $t0,PDL_MI_AFTER($s0)
    sw      $t1,PDL_PI_AFTER($s0)
    sw      $t2,PDL_CAUSE_AFTER($s0)
    lw      $t0,0($s3)
    lw      $t1,4($s3)
    sw      $t0,PDL_CURSOR($s0)
    sw      $t1,PDL_CURSOR+4($s0)
    lui     $a2,%hi(PDL_CODE+pdl_target-pdl_image)
    addiu   $a2,$a2,%lo(PDL_CODE+pdl_target-pdl_image)
    cache   0x04,0($a2)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,PDL_TAGS+4($s0)
    ori     $t0,$zero,PDL_MARKER
    sw      $t0,PDL_DONE($s0)
.Lreturn:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .org pdl_image+PDL_CODE_BYTES

pdl_aligned:
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    .word 0x08000000 | (((PDL_CODE+pdl_poll-pdl_image) >> 2) & 0x03ffffff)
     nop
    .org pdl_aligned+64
