#include "mi_init_consume_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.mi_init_consume_image,"a",@progbits
    .balign 32
    .globl accu_mi_consume_image, accu_mi_consume_op, accu_mi_consume_end, accu_mi_consume_load, accu_mi_consume_store

accu_mi_consume_image:
    /* a0: disjoint DMEM output, a1: target, a2: explicit clear arm,
       a3: wait for a read-only RI bank transition after the load. */
    lui    $t0,0xa430
    lui    $t1,0xa470
    li     $v0,MIX_PAYLOAD
    move   $v1,$zero
    lw     $t8,16($t1)
    lw     $t2,0($t0)
    ori    $t9,$zero,MIX_SET
    sw     $t9,0($t0)
    sync
    lw     $t3,0($t0)
    move   $t4,$t3
    ori    $k0,$zero,MIX_ACTIVE
    bne    $t3,$k0,.Lreject
     nop
    beqz   $a2,.Lissue
     nop
    ori    $t9,$zero,MIX_ACTIVE
    sw     $t9,0($t0)          /* bit 7 clears INIT in a command write */
    sync
    lw     $t4,0($t0)
    ori    $t9,$zero,MIX_LENGTH
    bne    $t4,$t9,.Lreject
     nop
.Lissue:
    mfc0   $k0,$9
accu_mi_consume_op:
    nop
    sync
    lw     $t5,0($t0)
    beqz   $a3,.Lobserve
     lui   $t7,(MIX_BANK >> 16)
    /* This read-only arm deliberately covers another BANK phase.
       No refresh change or DMA request occurs anywhere in the aperture. */
.Lpoll:
    lw     $t9,16($t1)
    xor    $a2,$t8,$t9
    and    $a2,$a2,$t7
    bnez   $a2,.Lobserved
     mfc0  $k1,$9
    subu   $a2,$k1,$k0
    sltiu  $a2,$a2,MIX_WATCH
    bnez   $a2,.Lpoll
     nop
    b      .Lrestore
     move  $a3,$zero
.Lobserve:
    lw     $t9,16($t1)
    mfc0   $k1,$9
.Lobserved:
    b      .Lrestore
     ori   $a3,$zero,MIX_MARK
.Lreject:
    move   $t5,$t4
    lw     $t9,16($t1)
    mfc0   $k0,$9
    move   $k1,$k0
    move   $a3,$zero
.Lrestore:
    /* While INIT is armed the CPU fetches from SP and uses registers
       for all witnesses. Confirm ordinary mode before any return. */
    ori    $a2,$zero,MIX_RESTORE
    sw     $a2,0($t0)
    sync
    lw     $t6,0($t0)
    move   $t7,$t6
.Lsafe:
    andi   $t1,$t7,MIX_UNSAFE
    beqz   $t1,.Lrecord
     nop
    sw     $a2,0($t0)
    sync
    b      .Lsafe
     lw    $t7,0($t0)
.Lrecord:
    sw     $t2,MIX_PRIME($a0)
    sw     $t3,MIX_SET_MODE($a0)
    sw     $t4,MIX_ARMED($a0)
    sw     $t5,MIX_OBSERVED($a0)
    sw     $t6,MIX_CLEAR($a0)
    sw     $t7,MIX_RESTORED($a0)
    sw     $t8,MIX_RI_BEFORE($a0)
    sw     $t9,MIX_RI_AFTER($a0)
    sw     $k0,MIX_OPEN($a0)
    sw     $k1,MIX_CLOSE($a0)
    sw     $v1,MIX_VALUE($a0)
    jr     $ra
     sw    $a3,MIX_DONE($a0)
accu_mi_consume_end:
accu_mi_consume_load:
    lw     $v1,0($a1)
accu_mi_consume_store:
    sw     $v0,0($a1)
    .set pop
