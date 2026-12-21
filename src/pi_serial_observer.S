#include "pi_serial_observer_layout.h"

    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.127.pi_serial_observer,"a",@progbits
    .balign 32
    .globl accu_pi_serial_observer

/* a0: launch deadline, a1: WR_LEN, a2: fixed output record,
 * a3: raw IRQ timeout, or zero for SDK delivery.
 * No report stores before the last observation. */
accu_pi_serial_observer:
    move    $t8,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,.Llaunch-1b
    addiu   $t1,$ra,.Lend-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    b       .Llaunch
     move   $ra,$t8

    .balign 32
.Llaunch:
    lui     $t0,0xa440
    lui     $t1,0xa460
    lui     $t2,0xa430
    mfc0    $t3,$9
    nop
    subu    $t3,$t3,$a0
    bgez    $t3,.Lmissed
     nop
.Lwait:
    mfc0    $t3,$9
    subu    $t3,$t3,$a0
    bltz    $t3,.Lwait
     nop
    lw      $t3,16($t0)
    mfc0    $t4,$9
    sw      $a1,12($t1)
    sync
    mfc0    $t5,$9
    lw      $t6,16($t1)
    move    $t7,$t4
    beqz    $a3,.Lfinish
     addu   $a3,$a3,$t4
    .balign 32
.Lpoll:
    mfc0    $t8,$9
    lw      $v0,8($t2)
    mfc0    $t9,$9
    andi    $v1,$v0,0x10
    bnez    $v1,.Lraw
     subu   $v1,$t9,$a3
    bltz    $v1,.Lpoll
     move   $t7,$t8
    b       .Lfinish
     nop
.Lraw:
    lw      $t8,16($t1)
    mfc0    $v1,$13
    sw      $t7,PI_SERIAL_OBS_IRQ($a2)
    sw      $t9,PI_SERIAL_OBS_IRQ+4($a2)
    sw      $v0,PI_SERIAL_OBS_MI($a2)
    sw      $t8,PI_SERIAL_OBS_STATUS($a2)
    sw      $v1,PI_SERIAL_OBS_CAUSE($a2)
.Lfinish:
    sw      $t3,PI_SERIAL_OBS_BEAM($a2)
    sw      $t4,PI_SERIAL_OBS_ISSUE($a2)
    sw      $t5,PI_SERIAL_OBS_ISSUE+4($a2)
    sw      $t6,PI_SERIAL_OBS_BUSY($a2)
    jr      $ra
     li     $v0,1
.Lmissed:
    jr      $ra
     move   $v0,$zero
    .balign 32
.Lend:
    .org accu_pi_serial_observer + PI_SERIAL_OBSERVER_BYTES
