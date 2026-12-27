#include "cbus_acceptance_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.cbus_acceptance_images,"a",@progbits
    .balign 32
    .globl cba_cpu, cba_cpu_end, cba_release, cba_offer, cba_reply

    .macro cba_triplet first,middle,last,distance
    mfc0    \first,$9
    nop
    nop
    mfc0    \middle,$9
    .rept \distance-1
    nop
    .endr
    mfc0    \last,$9
    .endm

    .macro cba_save3 offset,first,middle,last
    sw      \first,\offset($a0)
    sw      \middle,\offset+4($a0)
    sw      \last,\offset+8($a0)
    .endm

cba_cpu:
    sd      $s0,CBA_SAVE($a0)
    sd      $s1,CBA_SAVE+8($a0)
    sd      $s2,CBA_SAVE+16($a0)
    sd      $s3,CBA_SAVE+24($a0)
    sd      $s4,CBA_SAVE+32($a0)
    sd      $s5,CBA_SAVE+40($a0)
    sd      $s6,CBA_SAVE+48($a0)
    sd      $gp,CBA_SAVE+56($a0)
    li      $t0,CBA_CODE
    addiu   $t1,$t0,cba_cpu_end-cba_cpu
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    lw      $at,CBA_ORIGIN($a0)
    lw      $a3,CBA_PHASE($a0)
    lw      $a1,CBA_DEST($a0)
    lw      $a2,CBA_WORD($a0)
    lw      $gp,CBA_SOURCE($a0)
    lw      $k0,CBA_DELAY($a0)
    lw      $k1,CBA_LAG($a0)
    sll     $k0,$k0,2
    sll     $k1,$k1,2
    li      $t9,CBA_CODE
    addiu   $t0,$t9,.Loffer_pad_end-cba_cpu
    subu    $k0,$t0,$k0
    addiu   $t0,$t9,.Lreply_pad_end-cba_cpu
    subu    $k1,$t0,$k1
    sync
    sru_refresh_poll
    beqz    $v1,.Lbad
     move   $s0,$v0
    move    $s1,$t7
    lw      $s2,16($t9)
2:  mfc0    $t0,$9
    subu    $t0,$t0,$s1
    sltiu   $t0,$t0,384
    bnez    $t0,2b
     nop

    /* The release and both CPU instruction slots stay at fixed PCs.
       Only the entry into each warmed NOP runway changes. */
    lui     $v1,0xa404
    ori     $v0,$zero,1
    li      $t9,CBA_CODE
    addiu   $t9,$t9,.Lphase_end-cba_cpu
    accu_count_phase_jump $at
    .rept 5
    nop
    .endr
.Lphase_end:
    b       .Lrelease
     nop
.Lrelease:
    cba_triplet $s3,$s4,$s5,5
    nop
cba_release:
    sw      $v0,16($v1)
    sync
    mfc0    $s6,$9
    jr      $k0
     nop
    .rept CBA_CPU_PAD
    nop
    .endr
.Loffer_pad_end:
    cba_triplet $t0,$t1,$t2,5
    nop
    bnezl   $a1,7f
cba_offer:
     sw     $a2,0($a1)
7:  jr      $k1
     move   $v1,$zero
    .rept CBA_REPLY_PAD
    nop
    .endr
.Lreply_pad_end:
    cba_triplet $t3,$t4,$t5,5
    nop
    bnezl   $gp,8f
cba_reply:
     lw     $v1,0($gp)
8:  or      $v1,$v1,$zero
    cba_triplet $t6,$t7,$t8,3

    /* Poll internal Cause for the terminal BREAK. The concurrent
       interval has no RI reads and no stack or sample accesses. */
    mfc0    $a1,$9
9:  mfc0    $a2,$13
    nop
    mfc0    $a3,$9
    andi    $a2,$a2,0x400
    bnez    $a2,10f
     subu   $t9,$a3,$s5
    sltiu   $t9,$t9,1000
    bnez    $t9,9b
     move   $a1,$a3
    b       .Lbad
     nop
10: cba_save3 CBA_RELEASE,$s3,$s4,$s5
    sw      $s6,CBA_RELEASED($a0)
    cba_save3 CBA_OFFER,$t0,$t1,$t2
    cba_save3 CBA_REPLY,$t3,$t4,$t5
    cba_save3 CBA_REPLY+12,$t6,$t7,$t8
    sw      $v1,CBA_VALUE($a0)
    addiu   $a1,$a1,-2
    sw      $a1,CBA_IRQ($a0)
    sw      $a3,CBA_IRQ+4($a0)
    sw      $s0,CBA_EDGE($a0)
    sw      $s1,CBA_EDGE+4($a0)
    sw      $s2,CBA_RI($a0)
    b       .Lreturn
     move   $v0,$zero
.Lbad:
    ori     $v0,$zero,1
.Lreturn:
    ld      $s0,CBA_SAVE($a0)
    ld      $s1,CBA_SAVE+8($a0)
    ld      $s2,CBA_SAVE+16($a0)
    ld      $s3,CBA_SAVE+24($a0)
    ld      $s4,CBA_SAVE+32($a0)
    ld      $s5,CBA_SAVE+40($a0)
    ld      $s6,CBA_SAVE+48($a0)
    ld      $gp,CBA_SAVE+56($a0)
    jr      $ra
     nop
    .balign 32
cba_cpu_end:

    .globl cba_rsp, cba_rsp_end, cba_break, cba_commands, cba_taps, cba_address_commands
cba_rsp:
    sw      $8,CBA_RSP_SAVE($zero)
    sw      $9,CBA_RSP_SAVE+4($zero)
    sw      $10,CBA_RSP_SAVE+8($zero)
    sw      $11,CBA_RSP_SAVE+12($zero)
    lw      $8,CBA_INPUT($zero)
    ori     $9,$zero,CBA_EMPTY
    ori     $10,$zero,CBA_EMPTY
    ori     $11,$zero,CBA_TAG
    .org cba_rsp+4*CBA_RSP_TAIL
    sw      $9,CBA_OBSERVED($zero)
    sw      $10,CBA_RETURNED($zero)
    sw      $11,CBA_MARKER($zero)
    lw      $8,CBA_RSP_SAVE($zero)
    lw      $9,CBA_RSP_SAVE+4($zero)
    lw      $10,CBA_RSP_SAVE+8($zero)
    lw      $11,CBA_RSP_SAVE+12($zero)
cba_break:
    break
     nop
cba_rsp_end:
cba_commands:
    mtc0    $8,$9               /* DPC_END, under FREEZE. */
    mtc0    $8,$4               /* SP_STATUS, set SIG1. */
    mfc0    $10,$9              /* The independent RSP read control. */
    sw      $11,CBA_DONOR($zero) /* Matched offer-time donor. */
cba_taps:
    mfc0    $9,$4               /* SP_STATUS. */
    mfc0    $9,$9               /* DPC_END. */
cba_address_commands:
    mtc0    $8,$0               /* Stage SP_MEM_ADDR without a length. */
    mtc0    $8,$1               /* Stage SP_DRAM_ADDR without a length. */
    .set pop
