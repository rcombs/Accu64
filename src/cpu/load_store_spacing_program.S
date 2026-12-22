#include "load_store_spacing_layout.h"
#include "count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.load_store_spacing_image,"a",@progbits
    .balign 32
    .globl lrs_image, lrs_end

    .macro itags offset
    li      $t3,LRS_CODE+LRS_FIRST_I_LINE
    addiu   $t4,$t3,32*LRS_I_LINES
    addiu   $t5,$a1,\offset
1:  cache   0x04,0($t3)
    addiu   $t3,$t3,32
    addiu   $t5,$t5,4
    mfc0    $t6,$28
    bne     $t3,$t4,1b
     sw     $t6,-4($t5)
    .endm

    .macro dtags offset,prepare
    move    $t4,$s0
    addiu   $t5,$a1,\offset
    move    $t8,$s1
    .if \prepare
    lw      $t2,LRS_COLD($a1)
    sll     $t2,$t2,13
    addu    $t3,$s0,$t2
    .endif
1:
    .if \prepare
    lw      $t0,0($t3)
    lw      $t1,16($t4)
    addiu   $t3,$t3,LRS_RECORD_BYTES
    .endif
    cache   0x05,0($t4)
    nop
    nop
    mfc0    $t6,$28
    nop
    nop
    sw      $t6,0($t5)
    cache   0x05,16($t4)
    nop
    nop
    mfc0    $t7,$28
    addiu   $t4,$t4,LRS_RECORD_BYTES
    addiu   $t5,$t5,8
    addiu   $t8,$t8,-1
    bnez    $t8,1b
     sw     $t7,-4($t5)
    .endm

lrs_image:
    sd      $s0,LRS_SAVED_REGS($a1)
    sd      $s1,LRS_SAVED_REGS+8($a1)
    sd      $s2,LRS_SAVED_REGS+16($a1)
    sd      $s3,LRS_SAVED_REGS+24($a1)
    sd      $s4,LRS_SAVED_REGS+32($a1)
    sd      $s5,LRS_SAVED_REGS+40($a1)
    sd      $s6,LRS_SAVED_REGS+48($a1)
    sd      $s7,LRS_SAVED_REGS+56($a1)
    move    $s0,$a0
    move    $s1,$a2
    move    $s2,$zero
    move    $s3,$zero
    mfc0    $t6,$28
    mfc0    $t7,$29
    sw      $t6,LRS_SAVED_TAG($a1)
    sw      $t7,LRS_SAVED_TAG+4($a1)
    li      $t3,LRS_CODE
    addiu   $t4,$t3,LRS_CODE_BYTES
1:  cache   0x14,0($t3)
    addiu   $t3,$t3,32
    bne     $t3,$t4,1b
     nop
    dtags   LRS_PRE,1
    itags   LRS_IPRE
    lui     $t3,0xa440
    lui     $t9,0xa470
    lw      $t4,16($t3)
    lw      $t5,16($t9)
    sw      $t4,LRS_BEAM($a1)
    sw      $t5,LRS_RI($a1)
    sync

    /* Open after a fresh RI bank edge and a last read in the demand
       page. Keep polling and all writes outside the measured window. */
    lui     $t3,1
    ori     $t2,$zero,2048
    move    $s4,$zero
    move    $s6,$zero
2:  mfc0    $t6,$9
    lw      $t4,16($t9)
    and     $t4,$t4,$t3
    mfc0    $s5,$9
    bnez    $t4,3f
     addiu  $t2,$t2,-1
    move    $s4,$t6
    ori     $s6,$zero,1
    b       4f
     nop
3:  bnez    $s6,5f
     nop
4:  bnez    $t2,2b
     nop
    move    $s4,$s5
    move    $s6,$zero
5:  lui     $t3,0x2000
    or      $t3,$a0,$t3
    lw      $s7,LRS_PRIME($t3)
    mfc0    $t6,$9
6:  subu    $t6,$t6,$s5
    sltiu   $t6,$t6,LRS_EDGE_AGE
    bnez    $t6,6b
     mfc0   $t6,$9

    li      $v0,LRS_STORE_WORD
    li      $v1,LRS_RESIDENT
    move    $t1,$v1
    li      $t9,LRS_CODE+LRS_PAD_OFF+20
    accu_count_phase_jump

    .org lrs_image + LRS_PAD_OFF
    .rept 5
    nop
    .endr
    b       .Lopen
     nop

    .org lrs_image + LRS_OPEN_OFF
.Lopen:
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
.Lrecurrence:
    nop
.Lbody:
    lw      $t0,0($a0)
    /* The independent resident operation and optional reload move
       within these six slots. A store can occupy DC and WB (§3.2.1). */
    .rept LRS_SLOTS
    nop
    .endr
    nop                         /* MFC1 replaces this for LWC1. */
    addu    $s2,$s2,$t0
    addu    $s3,$s3,$t1
    addiu   $a0,$a0,LRS_RECORD_BYTES
    addiu   $a2,$a2,-1
    bnez    $a2,.Lbody
     nop
    .if (. - .Lbody) != LRS_BODY_CLOCKS * 4
    .error "store-spacing body length"
    .endif

    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
    sync
    mfc0    $a3,$9
    sw      $t3,LRS_STAMP($a1)
    sw      $t4,LRS_STAMP+4($a1)
    sw      $t5,LRS_STAMP+8($a1)
    sw      $t6,LRS_STAMP+12($a1)
    sw      $t7,LRS_STAMP+16($a1)
    sw      $t8,LRS_STAMP+20($a1)
    sw      $a3,LRS_ORDERED($a1)
    sw      $s4,LRS_EDGE($a1)
    sw      $s5,LRS_EDGE+4($a1)
    sw      $s6,LRS_ANCHORED($a1)
    sw      $s7,LRS_PRIME_VALUE($a1)
    sw      $s2,LRS_DEMAND_SUM($a1)
    sw      $s3,LRS_OP_SUM($a1)
    lui     $t3,0xa440
    lui     $t9,0xa470
    lw      $t4,16($t3)
    lw      $t5,16($t9)
    sw      $t4,LRS_BEAM+4($a1)
    sw      $t5,LRS_RI+4($a1)
    dtags   LRS_POST,0
    itags   LRS_IPOST
    lw      $t6,LRS_SAVED_TAG($a1)
    lw      $t7,LRS_SAVED_TAG+4($a1)
    mtc0    $t6,$28
    mtc0    $t7,$29
    ld      $s0,LRS_SAVED_REGS($a1)
    ld      $s1,LRS_SAVED_REGS+8($a1)
    ld      $s2,LRS_SAVED_REGS+16($a1)
    ld      $s3,LRS_SAVED_REGS+24($a1)
    ld      $s4,LRS_SAVED_REGS+32($a1)
    ld      $s5,LRS_SAVED_REGS+40($a1)
    ld      $s6,LRS_SAVED_REGS+48($a1)
    ld      $s7,LRS_SAVED_REGS+56($a1)
    jr      $ra
     nop
    .org lrs_image + LRS_CODE_BYTES
lrs_end:
    .set pop

#include "memory/resident_word_overlap_program.inc"

#include "dcache/horizontal_return_to_hit_program.inc"

#include "dcache/clean_return_spacing_program.inc"
