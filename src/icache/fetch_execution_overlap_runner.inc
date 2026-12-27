#include "fetch_execution_overlap_layout.h"

    .section .rodata.accu64.fetch_execution_overlap,"a",@progbits
    .balign 32
    .globl accu_fxo_runner, accu_fxo_ops

    /* Same fixed arena, Count gate, row prime and resident close as SIS1.
       $a1 is the actual execution address; $a2 selects tag preparation.
       Saving state and seeding results precede warming and the BANK poll. */
accu_fxo_runner:
    addiu   $sp,$sp,-72
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    mfhi    $t0
    mflo    $t1
    sd      $t0,48($sp)
    sd      $t1,56($sp)
    mfc0    $t0,$5
    sw      $t0,64($sp)
    ori     $s1,$zero,0x6000
    bne     $s1,$t0,.Lfxo_mask
     nop
    move    $s1,$zero
.Lfxo_mask:
    ori     $t0,$zero,FXO_MARK_HI
    ori     $t1,$zero,FXO_MARK_LO
    mthi    $t0
    mtlo    $t1
    dli     $s2,FXO_LEFT
    dli     $s3,FXO_RIGHT
    sll     $s4,$s2,0
    sll     $s5,$s3,0
    li      $t0,SRU_LEFT
    li      $t1,SRU_RIGHT
    li      $t2,SRU_POISON
    mtc1    $t0,$f8
    mtc1    $t1,$f10
    mtc1    $t2,$f12
    ctc1    $zero,$31
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,SIS_TAGLO($a0)
    sw      $t1,SIS_TAGHI($a0)

    li      $t0,SIS_RUNNER
    addiu   $t1,$t0,FXO_RUNNER_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sltiu   $t0,$a2,FXO_UNCACHED
    beqz    $t0,.Lfxo_nocache
     nop
    cache   0x14,0($a1)
    cache   0x14,32($a1)
    cache   0x14,96($a1)
    bnez    $a2,.Lfxo_cold
     nop
    b       .Lfxo_cached
     cache  0x14,64($a1)
.Lfxo_cold:
    cache   0x10,64($a1)
.Lfxo_cached:
    sync
    tags    SIS_BEFORE
    b       .Lfxo_edge
     nop
.Lfxo_nocache:
    li      $t1,SIS_RUNNER+SIS_CLOSE_OFF
    tag     $t1,0,SIS_BEFORE+16
.Lfxo_edge:
    lw      $t8,SIS_ORIGIN($a0)
    sru_refresh_poll
    sw      $v0,SIS_EDGE($a0)
    sw      $t7,SIS_EDGE+4($a0)
    beqz    $v1,.Lfxo_restore
     addiu  $t7,$t7,SIS_AGE
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t7
    bltz    $t0,1b
     nop

    /* Final uncached prime uses the selected RDRAM row even when
       the body is about to run from SP. All subsequent work through
       the closing stamps is register-only apart from instruction fetch. */
    li      $t0,(SIS_SAME | 0x20000000)
    lw      $s0,-SIS_PRIME_OFFSET($t0)
    lui     $t9,%hi(SIS_RUNNER+.Lfxo_phase_branch-accu_fxo_runner)
    addiu   $t9,$t9,%lo(SIS_RUNNER+.Lfxo_phase_branch-accu_fxo_runner)
    accu_count_phase_jump $t8
    .balign 32
    .space 24,0
.Lfxo_phase_branch:
    b       .Lfxo_open
     nop
    .balign 32
.Lfxo_open:
    mfc0    $t5,$9
    lui     $t9,%hi(SIS_RUNNER+SIS_CLOSE_OFF)
    addiu   $t9,$t9,%lo(SIS_RUNNER+SIS_CLOSE_OFF)
    mfc0    $t6,$9
    nop
    nop
    nop
    nop
    /* A KSEG1 target fetch can stall the branch delay instruction.
       Close the opening triplet while the CPU is still resident. */
    mfc0    $t7,$9
    jr      $a1
     nop

    .org accu_fxo_runner+SIS_CLOSE_OFF
.Lfxo_close:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    mfc0    $t2,$9
    sw      $t5,SIS_STAMP($a0)
    sw      $t6,SIS_STAMP+4($a0)
    sw      $t7,SIS_STAMP+8($a0)
    sw      $t0,SIS_STAMP+12($a0)
    sw      $t1,SIS_STAMP+16($a0)
    sw      $t2,SIS_STAMP+20($a0)
    lui     $t0,0xa470
    lw      $t1,16($t0)
    mfc0    $t0,$9
    sw      $t1,SIS_RI($a0)
    sw      $t0,FXO_END($a0)

    /* A return-slot producer can be the last instruction in the body.
       Leave at least a full DIVU latency before reading HI/LO or COP1.
       VR4300 UM Table 3-12 and §7.5.6. */
    .space 37*4,0
    mfhi    $t5
    mflo    $t6
    sd      $t5,FXO_HI($a0)
    sd      $t6,FXO_LO($a0)
    mfc1    $t2,$f12
    cfc1    $t3,$31
    mfc0    $t4,$5
    sw      $t2,SIS_PRODUCT($a0)
    sw      $t3,SIS_FCSR($a0)
    sw      $t4,SIS_MASK($a0)
    sw      $v0,SIS_MARKER($a0)
    sw      $s0,SIS_PRIMED($a0)
    sltiu   $t0,$a2,FXO_UNCACHED
    beqz    $t0,.Lfxo_close_tag
     nop
    tags    SIS_AFTER
    b       .Lfxo_ready
     nop
.Lfxo_close_tag:
    li      $t1,SIS_RUNNER+SIS_CLOSE_OFF
    tag     $t1,0,SIS_AFTER+16
.Lfxo_ready:
    ori     $t0,$zero,1
    sw      $t0,SIS_READY($a0)
.Lfxo_restore:
    lw      $t0,SIS_TAGLO($a0)
    lw      $t1,SIS_TAGHI($a0)
    lw      $t2,64($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    mtc0    $t2,$5
    ld      $t0,48($sp)
    ld      $t1,56($sp)
    mthi    $t0
    mtlo    $t1
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    jr      $ra
     addiu  $sp,$sp,72
    .org accu_fxo_runner+FXO_RUNNER_BYTES

accu_fxo_ops:
    nop
    multu   $s4,$s5
    mul.s   $f12,$f8,$f10
    mult    $s4,$s5
    dmultu  $s2,$s3
    divu    $zero,$s4,$s5
    add.s   $f12,$f8,$f10
    mtc0    $s1,$5
