#include "ipl_watch_return_layout.h"

    .section .rodata.ipl_watch_return,"a",@progbits
    .set noreorder
    .set noat
    .set push

    .balign 32
    .globl iwr_vector, iwr_vector_end
iwr_vector:
    mfc0    $k1,$9                   /* RIT1's first regular-vector opcode. */
    j       IWR_HANDLER
     sw     $k1,IWR_H_ENTRY($t7)
iwr_vector_end:

    .balign 32
    .globl iwr_handler, iwr_handler_end, iwr_resume_op, iwr_close_op
iwr_handler:
    /* VR4300 UM §6.4.17. Capture EPC and the untouched destination
       before changing EPC or rearming for the optional second hit. */
    mfc0    $k0,$13
    mtc0    $zero,$18
    nop
    sw      $k0,IWR_H_CAUSE($t7)
    mfc0    $t4,$14
    mfc0    $t3,$12
    .globl iwr_previous_slot
iwr_previous_slot:
    nop
    sw      $t4,IWR_H_EPC($t7)
    sw      $t3,IWR_H_STATUS($t7)
    lw      $t3,0($a0)
    sw      $t2,IWR_H_REG($t7)
    sw      $t3,IWR_H_WORD($t7)
    lw      $t3,IWR_HITS($a2)
    lui     $k1,0x8000
    ori     $k1,$k1,0x7c
    and     $k0,$k0,$k1
    ori     $k1,$zero,0x5c
    addiu   $t3,$t3,1
    bne     $k0,$k1,.Liwr_abort
     sw     $t3,IWR_HITS($a2)
    lw      $t3,IWR_H_EXPECTED($t7)
    nop
    bne     $t4,$t3,.Liwr_abort
     subu   $t3,$t7,$a2
    addiu   $t3,$t3,-IWR_HIT0
    addu    $a3,$a3,$t3             /* Separate publication lines in two-hit arms. */
iwr_resume_op:
    addiu   $t4,$t4,0               /* Reissue; the pure-return visitor adds four. */
    mtc0    $t4,$14
    mtc0    $t8,$18
    .globl iwr_rearm_slot
iwr_rearm_slot:
    move    $t8,$zero
    addiu   $t7,$t7,IWR_HIT_BYTES
    .globl iwr_tail_slot
iwr_tail_slot:
    sync
    /* Keep RIT1's four intervening instructions before ERET in every arm. */
    mfc0    $k1,$9
    nop
    nop
iwr_close_op:
    sw      $k1,0($a3)
    sync
    eret
     nop
.Liwr_abort:
    ori     $t3,$zero,1
    sw      $t3,IWR_ABORTED($a2)
    lui     $t4,IWR_ABORT>>16
    ori     $t4,$t4,IWR_ABORT&0xffff
    mtc0    $t4,$14
    nop
    nop
    nop
    eret
     nop
    /* Each padded visitor uses the same ERET PC. The installer positions
       the four-opcode closing sequence within this NOP runway. */
    .balign 32
    .globl iwr_tail, iwr_tail_ops, iwr_save_previous, iwr_keep_rearm, iwr_train_route
iwr_tail:
    .rept IWR_RETURN_PAD+4
    nop
    .endr
    sync
    eret
     nop
iwr_train_route:
    bnez    $t3,iwr_tail
     move   $t8,$zero
    /* The second hit keeps its uncontended observer schedule and an
       uncached closing store in every first-slot treatment. */
    lui     $t3,0x2000
    or      $a3,$a3,$t3
    sync
    mfc0    $k1,$9
    nop
    nop
    sw      $k1,0($a3)
    sync
    eret
     nop
iwr_handler_end:

iwr_tail_ops:
    mfc0    $k1,$9
    nop
    move    $t5,$k1
    sw      $k1,0($a3)
iwr_save_previous:
    sw      $t5,IWR_H_PREVIOUS_LEAVE($t7)
iwr_keep_rearm:
    move    $t3,$t8

    .globl iwr_reg_close, iwr_skip_resume, iwr_store, iwr_nop
iwr_reg_close:
    or      $t5,$k1,$zero
iwr_skip_resume:
    addiu   $t4,$t4,4
iwr_store:
    sw      $a1,0($a0)
iwr_nop:
    nop

    .balign 32
    .globl iwr_launch, iwr_launch_end
iwr_launch:
    /* Finish the I-cache fills before warming the two D-cache lines.
       The same physical cached image is warmed in IMEM visits. */
    lui     $t0,IWR_VECTOR>>16
    cache   0x14,(IWR_VECTOR&0xffff)($t0)
    lui     $t0,IWR_HANDLER>>16
    .irp off,0,32,64,96,128,160,192,224,256,288,320,352
    cache   0x14,((IWR_HANDLER&0xffff)+\off)($t0)
    .endr
    .irp off,0,32,64,96,128,160,192,224,256,288,320,352
    cache   0x14,((IWR_RAM&0xffff)+\off)($t0)
    .endr
    move    $v1,$a0
    lw      $a0,0($v1)
    lw      $a3,4($v1)
    lw      $a2,8($v1)
    lw      $t9,12($v1)
    lw      $t6,16($v1)
    lw      $t8,20($v1)
    lw      $a1,24($v1)
    lw      $t5,28($v1)
    addiu   $t7,$a2,IWR_HIT0
    /* Publish uses either alias, but only the cached one is warmed. */
    lui     $t0,0xdfff
    ori     $t0,$t0,0xffff
    and     $t0,$a3,$t0
    lw      $t4,0($a0)
    lw      $t4,0($t0)
    lw      $t4,32($t0)
    sync
    mtc0    $t6,$18
    nop
    nop
    lui     $t3,IWR_LAUNCH>>16
    ori     $t3,$t3,(IWR_LAUNCH&0xffff)+(.Liwr_runway-iwr_launch)+20
    sll     $t5,$t5,2
    subu    $t3,$t3,$t5
    jr      $t3
     nop
.Liwr_runway:
    .rept 5
    nop
    .endr
    /* Three CPU clocks distinguish the launch stamp's Count half.
       Keep both stamps in registers until after the final marker. */
    mfc0    $v0,$9
    nop
    nop
    mfc0    $v1,$9
    jr      $t9
     nop
    .org iwr_launch + (IWR_ABORT - IWR_LAUNCH)
    jr      $ra
     nop
iwr_launch_end:

    .macro iwr_open
    lui     $t2,IWR_REGISTER_SEED>>16
    ori     $t2,$t2,IWR_REGISTER_SEED&0xffff
    move    $k1,$zero
    mfc0    $t0,$9
    .endm

    .macro iwr_end
    mfc0    $t1,$9                   /* First resumed opcode in pure-return visits. */
    lui     $t3,0x2000
    or      $t4,$a3,$t3
    xor     $t3,$t4,$t3
    lw      $t3,0($t3)
    lw      $t4,0($t4)
    sw      $t0,IWR_BEFORE($a2)
    sw      $t1,IWR_AFTER($a2)
    sw      $t2,IWR_VALUE($a2)
    sw      $k1,IWR_LEAVE($a2)
    sw      $t3,IWR_CACHED($a2)
    sw      $t4,IWR_BACKING($a2)
    sw      $v0,IWR_LAUNCH_FIRST($a2)
    sw      $v1,IWR_LAUNCH_SECOND($a2)
    addiu   $t3,$a2,IWR_HIT0+2*IWR_HIT_BYTES
    bne     $t7,$t3,.Liwr_finish\@
     lui    $t3,0x2000
    or      $t4,$a3,$t3
    xor     $t3,$t4,$t3
    lw      $t3,-32($t3)
    lw      $t4,-32($t4)
    sw      $t3,IWR_FIRST_CACHED($a2)
    sw      $t4,IWR_FIRST_BACKING($a2)
.Liwr_finish\@:
    jr      $ra
     nop
    .endm

    .balign 32
    .globl iwr_leaf, iwr_site, iwr_leaf_end
iwr_leaf:
    iwr_open
iwr_site:
    lw      $t2,0($a0)
    iwr_end
iwr_leaf_end:

    .balign 32
    .globl iwr_gap_leaf, iwr_gap_slot, iwr_gap_site, iwr_gap_leaf_end
iwr_gap_leaf:
    lui     $t2,IWR_REGISTER_SEED>>16
    ori     $t2,$t2,IWR_REGISTER_SEED&0xffff
    move    $k1,$zero
iwr_gap_slot:
    nop
    nop
    nop
    mfc0    $t0,$9
iwr_gap_site:
    lw      $t2,0($a0)
    iwr_end
iwr_gap_leaf_end:

    .macro train name,gap
    .balign 32
    .globl iwr_\name, iwr_\name\()_store, iwr_\name\()_load, iwr_\name\()_end
iwr_\name:
    iwr_open
iwr_\name\()_store:
    sw      $a1,0($a0)
    .rept \gap
    nop
    .endr
iwr_\name\()_load:
    lw      $t2,0($a0)
    iwr_end
iwr_\name\()_end:
    .endm
    train train_short,7
    train train_long,33

    .set pop
