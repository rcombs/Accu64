#include "uncached_train_primer_ivw_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.190.ipr,"a",@progbits
    .balign 32
    .globl ipr_image,ipr_runway,ipr_load,ipr_witness,ipr_end,ipr_stores,ipr_open,ipr_sham

    .macro ipr_open_stamp first,second,third
    mfc0    \first,$9
    nop
    nop
    mfc0    \second,$9
    nop
    nop
    nop
    nop
    mfc0    \third,$9
    .endm

    .macro ipr_close_stamp first,second,third
    mfc0    \first,$9
    nop
    nop
    mfc0    \second,$9
    nop
    nop
    mfc0    \third,$9
    .endm

ipr_image:
    addiu   $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    move    $s0,$a0
    lw      $s1,IPR_PORT($s0)
    lw      $s3,IPR_WITNESS_PORT($s0)
    lw      $s5,IPR_GATE($s0)
    lw      $a3,IPR_GATE_PHASE($s0)
    lw      $s7,IPR_ORIGIN($s0)
    li      $s2,IPR_PRIMER|0x20000000
    li      $s4,UTP_STORE_VALUE
    li      $s6,0xa4700010
    addiu   $t0,$a1,ipr_end-ipr_image
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t0,1b
     nop

    /* Use UTP1's previous-opening to changed-closing BANK bracket. */
    lui     $t7,1
    mfc0    $t5,$9
    addiu   $t8,$t5,24000
    lw      $v1,0($s6)
2:  mfc0    $t0,$9
    lw      $t1,0($s6)
    mfc0    $t2,$9
    xor     $t3,$v1,$t1
    and     $t3,$t3,$t1
    and     $t3,$t3,$t7
    bnez    $t3,3f
     subu   $t4,$t2,$t8
    move    $t5,$t0
    bltz    $t4,2b
     move   $v1,$t1
    b       .Lipr_return
     nop
3:  addu    $s5,$s5,$t2
    sw      $v1,IPR_RI($s0)
    sw      $t1,IPR_RI+4($s0)
    sw      $t5,IPR_EDGE($s0)
    sw      $t2,IPR_EDGE+4($s0)
    sw      $s5,IPR_GATE($s0)
    sync

    /* Finish the setup with the same two row opens in every visit.
       After these loads, no stack, trace, device or other RAM access
       occurs until the designated stores, primer and single witness. */
    li      $t0,IPR_RESET_OTHER|0x20000000
    li      $t1,IPR_RESET_LOCAL|0x20000000
    lw      $a1,0($t0)
    lw      $a2,0($t1)
    xor     $a2,$a2,$zero
    bal     4f
     nop
4:  addiu   $t9,$ra,.Lipr_pad-4b+20
5:  mfc0    $t8,$9
    subu    $t8,$t8,$s5
    bltz    $t8,5b
     nop
    accu_count_phase_jump $s7
.Lipr_pad:
    .rept 5
    nop
    .endr
    b       .Lipr_start
     nop
.Lipr_start:
    /* Six clocks preserve the aligned phase and leave explicit blank
       timestamps for the gaps too short for their own opening triplet. */
    move    $t3,$zero
    move    $t4,$zero
    move    $t5,$zero
    nop
    nop
    nop
    ipr_open_stamp $t0,$t1,$t2
ipr_runway:
    /* VR4300 UM §§4.9 and 12.5.4. The patched SWs can retire into
       the write buffer. A zero gap puts the last SW beside the LW. */
    .space 4*IPR_RUNWAY,0
ipr_load:
    lw      $v0,0($s2)
    xor     $v0,$v0,$zero
    ipr_close_stamp $t6,$t7,$t8

    /* Wait in registers for the sole witness. No SYNC or read is used
       as a drain between the primer and this probe of the idle row. */
    nop
    nop
    nop
    addiu   $s5,$t8,IPR_WITNESS_DELAY
6:  mfc0    $t9,$9
    subu    $t9,$t9,$s5
    bltz    $t9,6b
     nop
    ipr_open_stamp $s1,$s2,$s4
ipr_witness:
    lw      $v1,0($s3)
    xor     $v1,$v1,$zero
    ipr_close_stamp $k0,$k1,$t9
    mfc0    $s5,$9
    lw      $s6,0($s6)
    mfc0    $s7,$9

    sw      $t0,IPR_STAMP($s0)
    sw      $t1,IPR_STAMP+4($s0)
    sw      $t2,IPR_STAMP+8($s0)
    sw      $t3,IPR_PRIMER_STAMP($s0)
    sw      $t4,IPR_PRIMER_STAMP+4($s0)
    sw      $t5,IPR_PRIMER_STAMP+8($s0)
    sw      $t6,IPR_CLOSE_STAMP($s0)
    sw      $t7,IPR_CLOSE_STAMP+4($s0)
    sw      $t8,IPR_CLOSE_STAMP+8($s0)
    sw      $s1,IPR_WITNESS_STAMP($s0)
    sw      $s2,IPR_WITNESS_STAMP+4($s0)
    sw      $s4,IPR_WITNESS_STAMP+8($s0)
    sw      $k0,IPR_WITNESS_STAMP+12($s0)
    sw      $k1,IPR_WITNESS_STAMP+16($s0)
    sw      $t9,IPR_WITNESS_STAMP+20($s0)
    sw      $v0,IPR_PRIMER_WORD($s0)
    sw      $v1,IPR_WITNESS_WORD($s0)
    sw      $a1,IPR_RESET_WORDS($s0)
    sw      $a2,IPR_RESET_WORDS+4($s0)
    sw      $s5,IPR_RI_AFTER($s0)
    sw      $s6,IPR_RI_AFTER+4($s0)
    sw      $s7,IPR_RI_AFTER+8($s0)
.Lipr_return:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32
ipr_end:
ipr_stores:
    .irp i,0,4,8,12
    sw      $s4,\i($s1)
    .endr
ipr_open:
    ipr_open_stamp $t3,$t4,$t5
ipr_sham:
    move    $v0,$zero
    .set pop
