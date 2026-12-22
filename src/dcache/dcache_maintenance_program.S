#include "dcache_maintenance_layout.h"
#include "rdram_fixtures.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.dcache_maintenance,"a",@progbits
    .balign 32

    /* VR4300 ch. 16, CACHE, and ch. 19, Table 19-1 note B.
       The untimed tag witness leaves two independent slots before MFC0. */
    .macro dmt_sample_tags offset
    lw      $t0,DMT_LENGTH($a2)
    addiu   $t1,$a2,\offset
    move    $t2,$a0
1:  cache   0x05,0($t2)
    addiu   $t2,$t2,16
    addiu   $t0,$t0,-1
    mfc0    $t3,$28
    nop
    nop
    sw      $t3,0($t1)
    bnez    $t0,1b
     addiu  $t1,$t1,4
    .endm

    .globl dmt_image
dmt_image:
    /* a0 is the measured base, a1 the optional same-index seed,
       a2 the disjoint sample, and a3 the desired modulo-six phase. */
    li      $t0,ACCU_SCRATCH_BASE+DMT_CODE_OFFSET
    addiu   $t1,$t0,DMT_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    lw      $t0,DMT_LENGTH($a2)
    move    $t1,$a0
    move    $t2,$a1
    mtc0    $zero,$28
    nop
    nop
    nop
    /* Complete any foreign dirty writeback before claiming the index.
       The invalid arm installs a known invalid tag. The two other arms
       acquire their clean tags through ordinary cached LW. */
2:  cache   0x01,0($t1)
    beqz    $a1,3f
     addiu  $t0,$t0,-1
    lw      $t6,0($t2)
    b       4f
     addiu  $t2,$t2,16
3:  cache   0x09,0($t1)
4:  bnez    $t0,2b
     addiu  $t1,$t1,16
    dmt_sample_tags DMT_PRE
    li      $t8,ACCU_SCRATCH_BASE+DMT_BURST_OFFSET
    lw      $t0,0($t8)
    sync
    li      $v0,DMT_STORE_WORD
    li      $t0,DMT_SENTINEL
    mtc0    $t0,$28
    move    $t2,$zero
    li      $t9,ACCU_SCRATCH_BASE+DMT_CODE_OFFSET+DMT_PAD+20
    accu_count_phase_jump

    .org dmt_image+DMT_PAD
    .rept 5
    nop
    .endr
    b       .Ldmt_open
     nop

    .org dmt_image+DMT_OPEN
.Ldmt_open:
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
    nop

    .org dmt_image+DMT_STORES
    /* Four optional disjoint warm stores, then two ordinary slots.
       Ch. 19 requires two non-load, non-CACHE instructions after a
       same-line SW, even though these stores target a different index. */
    .rept 4
    nop
    .endr
    nop
    nop

    .org dmt_image+DMT_BRANCH
    nop                             /* Optional taken BEQ to CACHE+4. */
    .org dmt_image+DMT_BODY
    .rept DMT_LINES+2
    nop
    .endr
    .org dmt_image+DMT_CLOSE
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9

    sw      $t3,DMT_STAMPS+0($a2)
    sw      $t4,DMT_STAMPS+4($a2)
    sw      $t5,DMT_STAMPS+8($a2)
    sw      $t6,DMT_STAMPS+12($a2)
    sw      $t7,DMT_STAMPS+16($a2)
    sw      $t8,DMT_STAMPS+20($a2)
    sw      $t2,DMT_CONSUMED($a2)
    dmt_sample_tags DMT_POST
    jr      $ra
     nop

    .org dmt_image+DMT_CODE_BYTES
    .globl dmt_patch_words
dmt_patch_words:
    cache   0x11,0($a0)
    cache   0x05,0($a0)
    sw      $v0,0($t8)
    mfc0    $t2,$28
    or      $t2,$t2,$zero
    beq     $zero,$zero,1f
     nop
1:
    .set pop
