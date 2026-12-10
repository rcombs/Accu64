#include "si_posted_control.h"

    .set noreorder
    .set noat
    .section .text.accu64.after_scopes.tail.si_posted_control_program,"ax",@progbits
    .macro control_access name, spacing
    .balign 32
    .globl \name
    .ent \name

/* a0: captured record, a1: first read address or zero,
   a2: store address or zero, a3: store value. */
\name:
    lui     $t8,%hi(\name)
    addiu   $t8,$t8,%lo(\name)
    lui     $t9,%hi(.Lcontrol_end_\@)
    addiu   $t9,$t9,%lo(.Lcontrol_end_\@)
.Lwarm_\@:
    cache   0x14,0($t8)
    addiu   $t8,$t8,32
    sltu    $v0,$t8,$t9
    bnez    $v0,.Lwarm_\@
     nop

    lui     $t8,0xa480
    lui     $t9,0xa430
    move    $t2,$zero
    move    $t3,$zero
    move    $t4,$zero
    beqz    $a2,.Lidle_\@
     nop
    mfc0    $t0,$9
    b       .Loffered_\@
     sw     $a3,0($a2)
.Lidle_\@:
    mfc0    $t0,$9
    b       .Loffered_\@
     nop
.Loffered_\@:
    mfc0    $t1,$9
    beqz    $a1,.Lsample_\@
     nop

    /* The first load can target PIF RAM, SI_STATUS, or MI. It always
       executes at this PC without an intervening MMIO observer. */
    .rept \spacing
    nop
    .endr
    mfc0    $t2,$9
    lw      $t3,0($a1)
    or      $t3,$t3,$zero
    mfc0    $t4,$9
.Lsample_\@:
    mfc0    $t5,$9
    lw      $t6,24($t8)
    lw      $t7,8($t9)
    mfc0    $v0,$9
    sw      $t0,PIF_CONTROL_OFFER($a0)
    sw      $t1,PIF_CONTROL_OFFER+4($a0)
    sw      $t2,PIF_CONTROL_READ($a0)
    sw      $t4,PIF_CONTROL_READ+4($a0)
    sw      $t3,PIF_CONTROL_VALUE($a0)
    sw      $t5,PIF_CONTROL_POST($a0)
    sw      $v0,PIF_CONTROL_POST+4($a0)
    sw      $t6,PIF_CONTROL_POST+8($a0)
    jr      $ra
     sw     $t7,PIF_CONTROL_POST+12($a0)
.Lcontrol_end_\@:
    .if .Lcontrol_end_\@ - \name > 0x400
    .error "PIF control scope exceeds its I-cache window"
    .endif
    .end \name
    .endm

    control_access accu_si_posted_control_access, 0
    control_access accu_si_posted_control_spaced, 16
