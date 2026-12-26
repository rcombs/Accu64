#include "ri_register_turn_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.rut_image,"a",@progbits
    .balign 32
    .globl rut_image,rut_return
    .globl rut_lw_ring,rut_lw_port,rut_use,rut_fold,rut_loop,rut_branch,rut_sync
    .globl rut_close,rut_jump,rut_close_end

    .macro rut_read lo,hi,word
    mfc0    \lo,$9
    lw      \word,0($s1)
    mfc0    \hi,$9
    .endm

    .macro rut_tag offset
    li      $t1,RUT_RESIDENT
    cache   0x05,0($t1)
    nop
    mfc0    $t0,$28
    sw      $t0,\offset($s0)
    .endm

rut_image:
    sd      $ra,RUT_SAVED($a0)
    sd      $s0,RUT_SAVED+8($a0)
    sd      $s1,RUT_SAVED+16($a0)
    sd      $s2,RUT_SAVED+24($a0)
    sd      $s3,RUT_SAVED+32($a0)
    sd      $s4,RUT_SAVED+40($a0)
    sd      $s5,RUT_SAVED+48($a0)
    sd      $s6,RUT_SAVED+56($a0)
    sd      $s7,RUT_SAVED+64($a0)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,RUT_TAG_SAVE($a0)
    sw      $t1,RUT_TAG_SAVE+4($a0)
    move    $s0,$a0
    li      $s1,0xa4700010
    move    $s2,$a2
    move    $s5,$a3
    lw      $s3,RUT_ORIGIN($s0)
    lw      $s4,RUT_LEAD($s0)
    lw      $s7,RUT_PHASE($s0)
    lw      $a0,RUT_ENTRY($s0)
    lw      $a2,RUT_TRIPS($s0)
    lw      $a3,RUT_BANK($s0)
    xori    $a3,$a3,1

    li      $t1,RUT_RESIDENT
    lw      $t0,0($t1)
    or      $t0,$t0,$zero
    rut_tag RUT_TAG_PRE
    move    $t0,$a1
    ori     $t1,$zero,64
1:  lw      $t0,0($t0)
    addiu   $t1,$t1,-1
    bnez    $t1,1b
     nop

    /* Everything from both BANK polls through the copied body and
       close stays in this single warmed, index-disjoint code image.
       The cached sentinel is the only optional timed cached data. */
    move    $t0,$s2
    addiu   $t1,$s2,RUT_CODE_BYTES
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    rut_read $k0,$k1,$t8
    addiu   $v0,$s0,RUT_PRE
3:  bal     .Ledge
     nop
    srl     $t5,$t8,16
    andi    $t5,$t5,1
    bne     $t5,$a3,3b
     nop
    bal     .Ledge
     addiu  $v0,$v0,RUT_EDGE_BYTES

    /* Anchor the opening to the midpoint of the second transition.
       Reopen the RAM row after the BANK poll and before the gate.
       The six-clock poll retains the selected DPC-relative phase. */
    addu    $s6,$t2,$s4
    addiu   $s6,$s6,-10
    ori     $t1,$zero,1
    sw      $t1,RUT_STAGE($s0)
    lw      $t0,0($a1)
    or      $t0,$t0,$zero
    move    $a3,$s7
    addiu   $t9,$s2,.Lgate-rut_image+20
    accu_count_phase_jump $s3
.Lgate:
    .rept 5
    nop
    .endr
    b       .Lpoll
     nop
    .balign 32
.Lpoll:
    mfc0    $v0,$9
    nop
    subu    $v0,$v0,$s6
    nop
    bltz    $v0,.Lpoll
     nop

    /* Setup uses six register slots. Account for these slots at the
       target: the last opening sample is 20 clocks after the poll. */
    move    $t0,$a1
    move    $t1,$a2
    srl     $t4,$t8,16
    andi    $t4,$t4,1
    move    $t5,$zero
    move    $t7,$zero
    mfc0    $t2,$9
    nop
    nop
    mfc0    $t3,$9
    nop
    nop
    nop
    nop
    mfc0    $t6,$9
    jr      $a0
     move   $a3,$zero

    /* The installer puts eight dependent LWs immediately before the
       selected pre-port pad. The selected port LW always has this PC. */
    .org rut_image+RUT_PORT_OFF
    .org rut_image+RUT_RETURN_OFF
rut_return:
    rut_read $k0,$k1,$t8
    sw      $k0,RUT_INITIAL($s0)
    sw      $k1,RUT_INITIAL+4($s0)
    sw      $t8,RUT_INITIAL+8($s0)
    sw      $t2,RUT_OPEN($s0)
    sw      $t3,RUT_OPEN+4($s0)
    sw      $t6,RUT_OPEN+8($s0)
    sw      $v0,RUT_CLOSE($s0)
    sw      $v1,RUT_CLOSE+4($s0)
    sw      $t9,RUT_CLOSE+8($s0)
    sw      $t0,RUT_POINTER($s0)
    sw      $a3,RUT_WORD($s0)
    sw      $t7,RUT_USED($s0)
    sw      $t5,RUT_CHANGES($s0)
    sw      $t1,RUT_LEFT($s0)
    rut_tag RUT_TAG_POST
    bal     .Ledge
     addiu  $v0,$s0,RUT_POST
    ori     $t0,$zero,2
    sw      $t0,RUT_STAGE($s0)
.Ldone:
    lw      $t0,RUT_TAG_SAVE($s0)
    lw      $t1,RUT_TAG_SAVE+4($s0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $ra,RUT_SAVED($s0)
    ld      $s1,RUT_SAVED+16($s0)
    ld      $s2,RUT_SAVED+24($s0)
    ld      $s3,RUT_SAVED+32($s0)
    ld      $s4,RUT_SAVED+40($s0)
    ld      $s5,RUT_SAVED+48($s0)
    ld      $s6,RUT_SAVED+56($s0)
    ld      $s7,RUT_SAVED+64($s0)
    jr      $ra
     ld     $s0,RUT_SAVED+8($s0)

    /* Keep the last sample of the old state and the first sample of
       the new state. BANK polarity alone does not count opportunities. */
.Ledge:
    mfc0    $v1,$9
    addiu   $v1,$v1,12000
    .balign 32
4:  rut_read $t0,$t1,$t4
    xor     $t5,$t8,$t4
    sll     $t5,$t5,15
    bltz    $t5,5f
     subu   $t5,$t1,$v1
    move    $k0,$t0
    move    $k1,$t1
    bltz    $t5,4b
     move   $t8,$t4
    b       .Ldone
     nop
5:  sw      $k0,0($v0)
    sw      $k1,4($v0)
    sw      $t8,8($v0)
    sw      $t0,12($v0)
    sw      $t1,16($v0)
    sw      $t4,20($v0)
    subu    $t2,$t1,$k0
    srl     $t2,$t2,1
    addu    $t2,$t2,$k0
    move    $k0,$t0
    move    $k1,$t1
    jr      $ra
     move   $t8,$t4
    .org rut_image+RUT_CODE_BYTES

rut_lw_ring:
    lw      $t0,0($t0)
rut_lw_port:
    lw      $a3,0($s5)
rut_use:
    /* VR4300 UM §4.6.5. Move one scheduled NOP here to expose
       the adjacent SRL dependency without lengthening the pair. */
    srl     $t7,$a3,16
rut_fold:
    andi    $t7,$t7,1
    xor     $t4,$t4,$t7
    addu    $t5,$t5,$t4
    move    $t4,$t7
rut_loop:
    addiu   $t1,$t1,-1
rut_branch:
    bnez    $t1,6f
     nop
6:
rut_sync:
    sync
rut_close:
    /* VR4300 UM §6.3.3. A 3/3 closing triplet captures the Count half. */
    mfc0    $v0,$9
    nop
    nop
    mfc0    $v1,$9
    nop
    nop
    mfc0    $t9,$9
rut_jump:
    nop
    nop
rut_close_end:
    .set pop
