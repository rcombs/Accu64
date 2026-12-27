#include "sequential_issue_stall_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.sequential_issue_stall,"a",@progbits
    .balign 32
    .globl accu_sis_runner, accu_sis_runner_end, accu_sis_body, accu_sis_mtc0, accu_sis_mul

    .macro tag base,offset,out
    cache   0x04,\offset(\base)
    nop
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,\out($a0)
    .endm

    .macro tags out
    li      $t1,SIS_RUNNER+SIS_CLOSE_OFF
    tag     $a1,0,\out
    tag     $a1,32,\out+4
    tag     $a1,64,\out+8
    tag     $a1,96,\out+12
    tag     $t1,0,\out+16
    .endm

accu_sis_runner:
    /* a0 points to the live record and a1 to the whole worker. a2
       selects the successor residency and a3 is the desired phase. */
    addiu   $sp,$sp,-16
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    li      $t0,SIS_RUNNER
    addiu   $t1,$t0,SIS_RUNNER_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    cache   0x14,0($a1)
    cache   0x14,32($a1)
    cache   0x14,96($a1)
    bnez    $a2,.Lcold
     nop
    b       .Lresidency
     cache  0x14,64($a1)
.Lcold:
    cache   0x10,64($a1)
.Lresidency:
    sync
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,SIS_TAGLO($a0)
    sw      $t1,SIS_TAGHI($a0)
    tags    SIS_BEFORE

    li      $t0,SRU_LEFT
    li      $t1,SRU_RIGHT
    li      $t2,SRU_POISON
    mtc1    $t0,$f8
    mtc1    $t1,$f10
    mtc1    $t2,$f12
    ctc1    $zero,$31
    mfc0    $s1,$5
    lw      $t8,SIS_ORIGIN($a0)

    sru_refresh_poll
    sw      $v0,SIS_EDGE($a0)
    sw      $t7,SIS_EDGE+4($a0)
    beqz    $v1,.Lrestore
     nop
    addiu   $t7,$t7,SIS_AGE
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t7
    bltz    $t0,1b
     nop

    /* The last deliberate memory access opens the predecessor's
       RDRAM row without filling its instruction-cache successor. */
    lui     $t0,0x2000
    or      $t0,$t0,$a1
    lw      $s0,-SIS_PRIME_OFFSET($t0)
    lui     $t9,%hi(SIS_RUNNER+.Lphase_branch-accu_sis_runner)
    addiu   $t9,$t9,%lo(SIS_RUNNER+.Lphase_branch-accu_sis_runner)
    accu_count_phase_jump $t8

    .balign 32
    nop
    .rept 5
    nop
    .endr
.Lphase_branch:
    b       .Lopen
     nop

    .balign 32
.Lopen:
    mfc0    $t5,$9
    lui     $t9,%hi(SIS_RUNNER+SIS_CLOSE_OFF)
    addiu   $t9,$t9,%lo(SIS_RUNNER+SIS_CLOSE_OFF)
    mfc0    $t6,$9
    nop
    nop
    nop
    jr      $a1
     mfc0   $t7,$9

    .org accu_sis_runner+SIS_CLOSE_OFF
.Lclose:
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
    mfc1    $t2,$f12
    cfc1    $t3,$31
    mfc0    $t4,$5
    sw      $t1,SIS_RI($a0)
    sw      $t2,SIS_PRODUCT($a0)
    sw      $t3,SIS_FCSR($a0)
    sw      $t4,SIS_MASK($a0)
    sw      $v0,SIS_MARKER($a0)
    sw      $s0,SIS_PRIMED($a0)
    tags    SIS_AFTER
    ori     $t0,$zero,1
    sw      $t0,SIS_READY($a0)
.Lrestore:
    lw      $t0,SIS_TAGLO($a0)
    lw      $t1,SIS_TAGHI($a0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    jr      $ra
     addiu  $sp,$sp,16
    .org accu_sis_runner+SIS_RUNNER_BYTES
accu_sis_runner_end:

    /* The tested line falls through to its sequential successor.
       The full prefix and suffix keep Count and the result reads
       clear of the boundary. See VR4300 UM Table 19-1 and §7.5.6. */
accu_sis_body:
    .org accu_sis_body+SIS_STALL_OFF
    .rept 8
    nop
    .endr
    ori     $v0,$zero,0x5a10
    .rept 7
    nop
    .endr
    ori     $v0,$v0,1
    .rept 5
    nop
    .endr
    jr      $t9
     nop
    .org accu_sis_body+SIS_BODY_BYTES
accu_sis_mtc0:
    mtc0    $s1,$5
accu_sis_mul:
    mul.s   $f12,$f8,$f10

#include "fetch_execution_overlap_runner.inc"
    .set pop
