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

#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl iwr_phase_vector, iwr_phase_vector_end
iwr_phase_vector:
    mfc0    $k1,$9
    j       IWR_HANDLER
     sw     $k1,0($t7)
iwr_phase_vector_end:

    .balign 32
    .globl iwr_phase_worker, iwr_phase_worker_end, iwr_phase_store, iwr_phase_return
iwr_phase_worker:
    beqz    $t5,.Lphase_close
     nop
    mfc0    $t3,$14
    mfc0    $t6,$13
    mtc0    $zero,$18
    lui     $t2,0x8000
    ori     $t2,$t2,0x7c
    and     $t2,$t6,$t2
    addiu   $k1,$zero,0x5c
    bne     $t2,$k1,.Lphase_abort
     nop
    bne     $t3,$t5,.Lphase_second
     nop
    sw      $t6,IWR_PHASE_CAUSE($a2)
    sw      $t3,IWR_PHASE_EPC($a2)
    mtc0    $a1,$14
    mtc0    $t8,$18
    addiu   $t7,$t7,4
.Lphase_close:
    move    $k0,$v1
    sync
    mfc0    $t4,$9
    nop
    nop
    /* Same closing MFC0, two NOPs, write slot, SYNC and ERET as RIT1.
       The preceding stamp pair resolves the half of the closing Count. */
    mfc0    $k1,$9
    nop
    nop
iwr_phase_store:
    sw      $k1,0($k0)
    sync
iwr_phase_return:
    eret
     nop

.Lphase_second:
    sw      $k0,IWR_PHASE_CLOSE_REG($a2)
    sw      $t6,IWR_PHASE_SECOND_CAUSE($a2)
    sw      $t3,IWR_PHASE_SECOND_EPC($a2)
    bne     $t3,$a1,.Lphase_abort
     nop
    /* WatchLo is clear. Reissue the harmless load to verify its data. */
    nop
    nop
    eret
     nop
.Lphase_abort:
    addiu   $t2,$zero,1
    sw      $t2,IWR_PHASE_ABORTED($a2)
    li      $t3,IWR_ABORT
    mtc0    $t3,$14
    nop
    nop
    nop
    eret
     nop
iwr_phase_worker_end:

    .globl iwr_phase_register_slot, iwr_phase_jump
iwr_phase_register_slot:
    move    $k0,$k1
iwr_phase_jump:
    jr      $a1

    .balign 32
    .globl iwr_phase_launch, iwr_phase_launch_end
iwr_phase_launch:
    /* The gate and Count pair must already be resident on the first visit.
       Its entire reachable cached launch path fits below +0x200. */
    lui     $t0,IWR_LAUNCH>>16
    ori     $t0,$t0,IWR_LAUNCH&0xffff
    addiu   $t1,$t0,0x200
.Lphase_warm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lphase_warm
     nop
    nop
    /* Warm the same image and addresses in every visitor. The initial
       watched load and the ERET target occupy separate I-cache lines. */
    li      $t0,IWR_VECTOR
    cache   0x14,0($t0)
    li      $t0,IWR_HANDLER
    .irp off,0,32,64,96,128,160,192,224
    cache   0x14,\off($t0)
    .endr
    li      $t0,IWR_RAM
    cache   0x14,0($t0)
    cache   0x14,IWR_PHASE_TRIGGER-IWR_RAM($t0)
    li      $t0,IWR_PHASE_FINISH
    cache   0x14,0($t0)
    cache   0x14,32($t0)
    move    $k0,$a0
    lw      $a0,0($k0)
    lw      $a1,4($k0)
    lw      $a2,8($k0)
    lw      $a3,12($k0)
    lw      $v0,16($k0)
    lw      $v1,20($k0)
    lw      $t5,24($k0)
    lw      $t8,28($k0)
    lw      $t6,32($k0)
    lw      $k1,36($k0)
    lw      $t0,0($a0)
    lw      $t1,8($a0)
    mtc0    $t6,$18
    sync
    lui     $t9,IWR_LAUNCH>>16
    ori     $t9,$t9,(IWR_LAUNCH&0xffff)+(.Lphase_runway-iwr_phase_launch)+20
.Lphase_wait:
    mfc0    $t0,$9
    subu    $t1,$t0,$k1
    bltz    $t1,.Lphase_wait
     nop
    accu_count_phase_jump $v0
.Lphase_runway:
    .space 20,0
    b       .Lphase_open
     nop
.Lphase_open:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    li      $t9,IWR_PHASE_FINISH
    li      $t7,IWR_SAMPLE+IWR_PHASE_ENTRY
    li      $t3,IWR_PHASE_TRIGGER
    jr      $t3
     nop
    .org iwr_phase_launch + (IWR_PHASE_FINISH - IWR_LAUNCH)
    mfc0    $t6,$9
    sw      $t0,IWR_PHASE_OPEN($a2)
    sw      $t1,IWR_PHASE_OPEN_NEXT($a2)
    sw      $t4,IWR_PHASE_PRE_CLOSE($a2)
    sw      $t6,IWR_PHASE_FINAL($a2)
    sw      $t2,IWR_PHASE_MARK($a2)
    /* The second handler already saved k0 in the two-hit visit. */
    bnez    $t8,.Lphase_done
     sw     $t2,IWR_PHASE_VALUE($a2)
    sw      $k0,IWR_PHASE_CLOSE_REG($a2)
    sw      $k1,IWR_PHASE_VALUE($a2)
.Lphase_done:
    jr      $ra
     nop
    .org iwr_phase_launch + (IWR_ABORT - IWR_LAUNCH)
    jr      $ra
     nop
iwr_phase_launch_end:

    .balign 32
    .globl iwr_phase_body, iwr_phase_body_end, iwr_phase_read
iwr_phase_body:
    mfc0    $t2,$9
    jr      $t9
     nop
    .org iwr_phase_body + IWR_PHASE_TRIGGER-IWR_RAM
    lw      $t2,0($a0)
    j       IWR_HANDLER
     nop
iwr_phase_body_end:
iwr_phase_read:
    lw      $t2,8($a0)
    .set pop
