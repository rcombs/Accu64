#include "resident_word_overlap_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.load_store_spacing_image,"a",@progbits
    .balign 32
    .globl rwo_image, rwo_end

    .macro rwo_itags offset
    li      $t3,LRS_CODE+RWO_FIRST_I_LINE
    addiu   $t4,$t3,32*RWO_I_LINES
    addiu   $t5,$a1,\offset
1:  cache   0x04,0($t3)
    addiu   $t3,$t3,32
    addiu   $t5,$t5,4
    mfc0    $t6,$28
    bne     $t3,$t4,1b
     sw     $t6,-4($t5)
    .endm

    .macro rwo_dtags offset
    cache   0x05,0($a0)
    nop
    nop
    mfc0    $t6,$28
    nop
    nop
    sw      $t6,\offset($a1)
    cache   0x05,0($v1)
    nop
    nop
    mfc0    $t6,$28
    nop
    nop
    sw      $t6,\offset+4($a1)
    .endm

rwo_image:
    /* a0 is the lead address and a2 the independently selected SW base.
       The actual store target is preloaded even for the ALU arm. */
    mfc0    $t6,$28
    mfc0    $t7,$29
    sw      $t6,RWO_SAVED_TAG($a1)
    sw      $t7,RWO_SAVED_TAG+4($a1)
    li      $t3,LRS_CODE
    addiu   $t4,$t3,RWO_CODE_BYTES
1:  cache   0x14,0($t3)
    addiu   $t3,$t3,32
    bne     $t3,$t4,1b
     nop
    lw      $v1,RWO_TARGET($a1)
    lw      $t0,0($a0)
    lw      $t2,0($v1)
    rwo_dtags RWO_DPRE
    rwo_itags RWO_IPRE
    sync
    li      $v0,RWO_LOAD_WORD           /* Independent source with the same SW payload. */
    li      $t0,RWO_SENTINEL
    move    $t2,$t0
    mtc1    $t0,$f4
    /* The phase jump uses raw Count modulo three. If the opening would
       straddle rollover, wait with only CP0 and cache-resident code. */
    mfc0    $t7,$9
    sltiu   $t7,$t7,-64
    bnez    $t7,3f
     nop
2:  mfc0    $t7,$9
    bltz    $t7,2b
     nop
3:
    li      $t9,LRS_CODE+RWO_PAD_OFF+20
    accu_count_phase_jump

    .org rwo_image + RWO_PAD_OFF
    .rept 5
    nop
    .endr
    b       .Lrwo_open
     nop

    .org rwo_image + RWO_OPEN_OFF
.Lrwo_open:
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

    .org rwo_image + RWO_BODY_OFF
    /* Each populated group has a load, an ALU or SW, and two NOPs.
       The last NOP keeps the next load clear of the store WB cycle
       described in VR4300 §3.2.1 and §4.6.7. */
    .rept RWO_SLOTS
    nop
    .endr

    .org rwo_image + RWO_CLOSE_OFF
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
    sync
    mfc0    $a3,$9
    sw      $t3,RWO_STAMP($a1)
    sw      $t4,RWO_STAMP+4($a1)
    sw      $t5,RWO_STAMP+8($a1)
    sw      $t6,RWO_STAMP+12($a1)
    sw      $t7,RWO_STAMP+16($a1)
    sw      $t8,RWO_STAMP+20($a1)
    sw      $a3,RWO_ORDERED($a1)
    sw      $t0,RWO_INT_VALUE($a1)
    mfc1    $t9,$f4
    sw      $t2,RWO_ALU_VALUE($a1)
    sw      $t9,RWO_COP_VALUE($a1)
    rwo_dtags RWO_DPOST
    rwo_itags RWO_IPOST
    lui     $t3,0x2000
    or      $t3,$t3,$v1
    lw      $t3,0($t3)
    lw      $t6,RWO_SAVED_TAG($a1)
    lw      $t7,RWO_SAVED_TAG+4($a1)
    sw      $t3,RWO_BEFORE_WB($a1)
    mtc0    $t6,$28
    mtc0    $t7,$29
    jr      $ra
     nop
    .org rwo_image + RWO_CODE_BYTES
rwo_end:
    .set pop
