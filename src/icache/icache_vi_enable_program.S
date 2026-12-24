#include "icache_vi_enable_layout.h"
#include "icache_bank_gate.inc"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.icache_vi_enable,"a",@progbits
    .balign 32
    .globl vfe_image, vfe_end, vfe_h_store, vfe_store, vfe_demand

    .macro pre_triplet first,middle,last
    mfc0    \first,$9
    nop
    nop
    mfc0    \middle,$9
    nop
    nop
    nop
    nop
    mfc0    \last,$9
    .endm

    /* a0 = live block, a1 = padding in CPU clocks, a2 = VI_CONTROL,
       a3 = phase relative to the quiet DPC Count origin. */
vfe_image:
    sd      $s0,VFE_SAVED($a0)
    sd      $s1,VFE_SAVED+8($a0)
    sd      $s2,VFE_SAVED+16($a0)
    sd      $s3,VFE_SAVED+24($a0)
    sd      $s4,VFE_SAVED+32($a0)
    sd      $s5,VFE_SAVED+40($a0)
    sd      $s6,VFE_SAVED+48($a0)
    sd      $s7,VFE_SAVED+56($a0)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,VFE_SAVED_TAG($a0)
    sw      $t1,VFE_SAVED_TAG+4($a0)
    lw      $at,VFE_ORIGIN($a0)
    lw      $t6,VFE_COLD($a0)
    lui     $s4,(VFE_CODE >> 16)
    ori     $s4,$s4,%lo(VFE_CODE+(.Lopening-vfe_image))
    sll     $a1,$a1,2
    subu    $s4,$s4,$a1
    lw      $a1,VFE_BANK_AGE($a0)
    li      $t4,VFE_CODE
    addiu   $t5,$t4,VFE_CODE_BYTES
1:  cache   0x14,0($t4)
    addiu   $t4,$t4,32
    bne     $t4,$t5,1b
     nop
    li      $s0,VFE_CODE+VFE_COLD_OFF
    beqz    $t6,2f
     nop
    cache   0x10,0($s0)
2:  cache   0x04,0($s0)
    nop
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,VFE_TAG_BEFORE($a0)
    sync

    /* Watch a rising BANK edge with refresh enabled. Carry the previous
       observation through the loop, including if the first edge falls. */
    lui     $t0,0xa470
    lui     $t2,1
    mfc0    $s1,$9
    lw      $t1,16($t0)
    addiu   $t5,$s1,ICACHE_BANK_TIMEOUT
3:  mfc0    $t3,$9
    lw      $s3,16($t0)
    mfc0    $s2,$9
    xor     $t4,$t1,$s3
    and     $t4,$t4,$s3
    and     $t4,$t4,$t2
    bnez    $t4,4f
     subu   $t4,$s2,$t5
    move    $s1,$t3
    bltz    $t4,3b
     move   $t1,$s3
    b       .Lrestore
     nop
4:  addu    $t5,$s2,$a1
5:  mfc0    $t3,$9
    subu    $t4,$t3,$t5
    bltz    $t4,5b
     nop

    /* The last physical RAM access opens the target's 2 KiB page.
       No sample stores, stack accesses or MMIO reads follow it. */
    li      $t0,(VFE_CODE | 0x20000000)+VFE_PRIME_OFF
    lw      $s6,0($t0)
    lui     $v0,0xa440
    ori     $s5,$zero,VFE_H_TOTAL
    lui     $t9,(VFE_CODE >> 16)
    ori     $t9,$t9,%lo(VFE_CODE+(.Lphase_pad-vfe_image)+20)
    accu_count_phase_jump $at
.Lphase_pad:
    .rept 5
    nop
    .endr
    b       .Loffer
     nop
.Loffer:
    mfc0    $v1,$9
vfe_h_store:
    sw      $s5,28($v0)         /* Replaced by NOP for settled H_TOTAL. */
    .rept 18
    nop
    .endr
    pre_triplet $t0,$t1,$t2
vfe_store:
    sw      $a2,0($v0)
    jr      $s4
     nop

    /* Both paths execute the same address for the sequential miss.
       The jump lands earlier or later in the already resident NOP run.
       The final opening stamp is the last word of the preceding line. */
    .org vfe_image+VFE_COLD_OFF-4*(VFE_MAX_PAD+9)
    .rept VFE_MAX_PAD
    nop
    .endr
.Lopening:
    pre_triplet $t3,$t4,$t5
vfe_demand:
    ori     $s7,$zero,VFE_SIGNATURE
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9

    sw      $t0,VFE_BEFORE($a0)
    sw      $t1,VFE_BEFORE+4($a0)
    sw      $t2,VFE_BEFORE+8($a0)
    sw      $t3,VFE_OPEN($a0)
    sw      $t4,VFE_OPEN+4($a0)
    sw      $t5,VFE_OPEN+8($a0)
    sw      $t6,VFE_CLOSE($a0)
    sw      $t7,VFE_CLOSE+4($a0)
    sw      $t8,VFE_CLOSE+8($a0)
    sw      $s1,VFE_RI_LO($a0)
    sw      $s2,VFE_RI_HI($a0)
    sw      $s3,VFE_RI_WORD($a0)
    sw      $s6,VFE_PRIME($a0)
    sw      $s7,VFE_RESULT($a0)
    sw      $v1,VFE_H_STAMP($a0)
    cache   0x04,0($s0)
    nop
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,VFE_TAG_AFTER($a0)
    ori     $t0,$zero,1
    sw      $t0,VFE_COMPLETE($a0)
.Lrestore:
    lw      $t0,VFE_SAVED_TAG($a0)
    lw      $t1,VFE_SAVED_TAG+4($a0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,VFE_SAVED($a0)
    ld      $s1,VFE_SAVED+8($a0)
    ld      $s2,VFE_SAVED+16($a0)
    ld      $s3,VFE_SAVED+24($a0)
    ld      $s4,VFE_SAVED+32($a0)
    ld      $s5,VFE_SAVED+40($a0)
    ld      $s6,VFE_SAVED+48($a0)
    ld      $s7,VFE_SAVED+56($a0)
    jr      $ra
     nop
    .org vfe_image+VFE_CODE_BYTES
vfe_end:
    .set pop
