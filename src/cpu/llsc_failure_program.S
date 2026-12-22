#include "llsc_failure_layout.h"
#include "count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .section .rodata.llsc_failure,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl scf_runner, scf_runner_end, scf_op, scf_load_slot
    .globl scf_sham, scf_sc, scf_sw, scf_lw

scf_runner:
    addiu   $sp,$sp,-48
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    move    $s0,$a0
    move    $s1,$a1
    move    $s2,$a2
    move    $s3,$a3
    lw      $s4,SCF_ORIGIN($s0)

    li      $t9,SCF_CODE
    addiu   $t1,$t9,scf_runner_end-scf_runner
1:  cache   0x14,0($t9)
    addiu   $t9,$t9,32
    bne     $t9,$t1,1b
     nop

    /* Match the linked address in every visit. As in #1643, ERET
       clears LLbit while preserving LLAddr (VR4300 UM, SC, pp. 487–488). */
    li      $a0,SCF_TARGET
    ll      $s5,0($a0)
    li      $t9,SCF_CODE
    addiu   $t9,$t9,.Lclear-scf_runner
    mtc0    $t9,$14
    .rept 8
    nop
    .endr
    eret
     nop
.Lclear:
    andi    $t0,$s1,SCF_HOT
    bnez    $t0,.Lhot
     nop
    b       .Ltag
     cache  0x11,0($a0)
.Lhot:
    lw      $t0,0($a0)
.Ltag:
    cache   0x05,0($a0)
    nop
    nop
    nop
    mfc0    $t0,$28
    mfc0    $t1,$17
    sw      $t0,SCF_TAGS($s0)
    sw      $t1,SCF_LLADDR($s0)

    sru_refresh_poll 4096
    sw      $v0,SCF_EDGE($s0)
    sw      $t7,SCF_EDGE+4($s0)
    beqz    $v1,.Lrestore
     addu   $s2,$s2,$t7
    sw      $s2,SCF_GATE($s0)
    sync
    li      $t9,SCF_PRIMER
    lw      $k0,0($t9)
    li      $a1,SCF_WRITTEN
    move    $t8,$a1
    andi    $t0,$s1,SCF_SW
    beqz    $t0,8f
     nop
    move    $t8,$zero
8:
    move    $v1,$zero
    move    $a3,$s3
7:  mfc0    $t0,$9
    subu    $t0,$t0,$s2
    bltz    $t0,7b
     nop
    li      $t9,SCF_CODE
    addiu   $t9,$t9,.Lpad-scf_runner+20
    accu_count_phase_jump $s4
.Lpad:
    .space 20,0
    b       .Lmeasure
     nop

    .balign 32
.Lmeasure:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
scf_op:
    nop
    mfc0    $t3,$9
    sll     $t7,$t8,2
    addu    $a0,$a0,$t7
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
scf_load_slot:
    nop
    addu    $v1,$v1,$zero
    mfc0    $a1,$9
    nop
    nop
    mfc0    $a2,$9
    nop
    nop
    mfc0    $a3,$9

    /* Indexed tag observation follows all Count samples. It cannot
       turn the separate load visit's cold target into a hit. */
    sw      $t0,SCF_COUNTS($s0)
    sw      $t1,SCF_COUNTS+4($s0)
    sw      $t2,SCF_COUNTS+8($s0)
    sw      $t4,SCF_COUNTS+12($s0)
    sw      $t5,SCF_COUNTS+16($s0)
    sw      $t6,SCF_COUNTS+20($s0)
    sw      $a1,SCF_COUNTS+24($s0)
    sw      $a2,SCF_COUNTS+28($s0)
    sw      $a3,SCF_COUNTS+32($s0)
    sw      $t3,SCF_RESULT_AT($s0)
    sw      $t8,SCF_RESULT($s0)
    sw      $a0,SCF_ADDRESS($s0)
    sw      $v1,SCF_WORD($s0)
    sw      $s5,SCF_LINK($s0)
    sw      $k0,SCF_PRIME($s0)
    li      $t9,0xa4700010
    lw      $t0,0($t9)
    sw      $t0,SCF_RI_CLOSE($s0)
    li      $a0,SCF_TARGET
    cache   0x05,0($a0)
    nop
    nop
    nop
    mfc0    $t0,$28
    mfc0    $t1,$17
    sw      $t0,SCF_TAGS+4($s0)
    sw      $t1,SCF_LLADDR+4($s0)
    li      $t9,SCF_TARGET|0x20000000
    lw      $t0,0($t9)
    sw      $t0,SCF_BACKING($s0)
    cache   0x15,0($a0)
    sync
    ori     $t0,$zero,1
    sw      $t0,SCF_DONE($s0)
.Lrestore:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    jr      $ra
     addiu  $sp,$sp,48
    .balign 32
scf_runner_end:

scf_sham:
    or      $t8,$zero,$zero
scf_sc:
    sc      $t8,0($a0)
scf_sw:
    sw      $a1,0($a0)
scf_lw:
    lw      $v1,0($a0)
    .set pop
