#include "si_posted_read.h"
#include "si_posted_probe.h"

    .set noreorder
    .set noat
    .section .text.accu64.after_scopes.si_posted_probe_program,"ax",@progbits

    .macro warm first,last
    lui     $t8,%hi(\first)
    addiu   $t8,$t8,%lo(\first)
    lui     $t9,%hi(\last)
    addiu   $t9,$t9,%lo(\last)
1:  cache   0x14,0($t8)
    addiu   $t8,$t8,32
    sltu    $v0,$t8,$t9
    bnez    $v0,1b
     nop
    .endm

    .macro save
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    .endm

    .macro restore
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .endm

    .balign 32
    .globl accu_si_posted_history_access
    .ent accu_si_posted_history_access
/* a0: result, a1: upload or sham, a2: Count delay after ACK or sham.
   SI_DRAM is prepared outside the capture. Keep all results in
   registers through the direct PIF read and its closing stamp. */
accu_si_posted_history_access:
    save
    warm    accu_si_posted_history_access,.Lhistory_end
    lui     $s0,0xa480
    lui     $s1,0xa430
    li      $s2,0xbfc007c0
    li      $t9,0x1fc007c0
    beqz    $a1,.Lhistory_sham
     mfc0   $s3,$9
    sw      $t9,16($s0)
    sync
    mfc0    $s4,$9
    lui     $t8,2                   /* WINDOW_COUNT */
.Lhistory_wait:
    lw      $t0,8($s1)
    andi    $v0,$t0,2
    beqz    $v0,.Lhistory_deadline
     nop
    lw      $t0,24($s0)
    andi    $v0,$t0,3
    beqz    $v0,.Lhistory_ack
     nop
.Lhistory_deadline:
    mfc0    $v0,$9
    subu    $v0,$v0,$s4
    sltu    $v0,$v0,$t8
    bnez    $v0,.Lhistory_wait
     nop
    sw      $s3,PIF_PROBE_OFFER($a0)
    sw      $s4,PIF_PROBE_OFFER+4($a0)
    b       .Lhistory_return
     move   $v0,$zero
.Lhistory_ack:
    mfc0    $s5,$9
    sw      $zero,24($s0)
    sync
    b       .Lhistory_before
     mfc0   $s6,$9
.Lhistory_sham:
    sync
    mfc0    $s4,$9
    mfc0    $s5,$9
    sync
    mfc0    $s6,$9
.Lhistory_before:
    mfc0    $s7,$9
    lw      $t0,24($s0)
    lw      $t1,8($s1)
    mfc0    $t2,$9
.Lhistory_gate:
    mfc0    $v0,$9
    subu    $v0,$v0,$s6
    sltu    $v0,$v0,$a2
    bnez    $v0,.Lhistory_gate
     nop

    mfc0    $t3,$9
    lw      $t4,0($s2)
    or      $t4,$t4,$zero
    mfc0    $t5,$9
    sw      $s3,PIF_PROBE_OFFER($a0)
    sw      $s4,PIF_PROBE_OFFER+4($a0)
    sw      $s5,PIF_PROBE_ACK($a0)
    sw      $s6,PIF_PROBE_ACK+4($a0)
    sw      $s7,PIF_PROBE_BEFORE($a0)
    sw      $t2,PIF_PROBE_BEFORE+4($a0)
    sw      $t0,PIF_PROBE_BEFORE+8($a0)
    sw      $t1,PIF_PROBE_BEFORE+12($a0)
    sw      $t3,PIF_PROBE_FIRST($a0)
    sw      $t4,PIF_PROBE_FIRST+4($a0)
    sw      $t5,PIF_PROBE_FIRST+8($a0)
    li      $v0,1
.Lhistory_return:
    restore
.Lhistory_end:
    .if .Lhistory_end - accu_si_posted_history_access > 0x400
    .error "PIF read-history body exceeds its I-cache window"
    .endif
    .end accu_si_posted_history_access

    .balign 32
    .globl accu_si_posted_edge_access
    .ent accu_si_posted_edge_access
/* a0: result, a1/a2: first and optional second register address,
   a3: Count delay and optional pre-aperture paired polling. */
accu_si_posted_edge_access:
    save
    warm    accu_si_posted_edge_access,.Ledge_end
    li      $t9,0xbfc007c0
    li      $t8,SI_POSTED_TAG
    lui     $s0,0xa480
    lui     $s1,0xa430
    andi    $s2,$a3,0xffff
    move    $s4,$zero
    move    $s5,$zero
    move    $s6,$zero
    move    $s7,$zero
    mfc0    $t0,$9
    b       .Ledge_anchor
     sw     $t8,0($t9)
.Ledge_anchor:
    mfc0    $t1,$9
    beq     $a3,$s2,.Ledge_gate
     addiu  $s3,$s2,-PIF_PROBE_TRAIN_LEAD
.Ledge_train:
    mfc0    $v0,$9
    subu    $v1,$v0,$t1
    sltu    $v1,$v1,$s3
    beqz    $v1,.Ledge_gate
     nop
    move    $s4,$v0
    lw      $s5,24($s0)
    lw      $s6,8($s1)
    b       .Ledge_train
     mfc0   $s7,$9

.Ledge_gate:
    mfc0    $v0,$9
    subu    $v0,$v0,$t1
    sltu    $v0,$v0,$s2
    bnez    $v0,.Ledge_gate
     nop

    mfc0    $t2,$9
    lw      $t3,0($a1)
    or      $t3,$t3,$zero
    mfc0    $t4,$9
    beqz    $a2,.Ledge_sham
     mfc0   $t5,$9
    lw      $t6,0($a2)
    or      $t6,$t6,$zero
    b       .Ledge_save
     mfc0   $t7,$9
.Ledge_sham:
    move    $t6,$zero
    or      $t6,$t6,$zero
    mfc0    $t7,$9
.Ledge_save:
    sw      $t0,PIF_PROBE_OFFER($a0)
    sw      $t1,PIF_PROBE_OFFER+4($a0)
    sw      $s4,PIF_PROBE_BEFORE($a0)
    sw      $s7,PIF_PROBE_BEFORE+4($a0)
    sw      $s5,PIF_PROBE_BEFORE+8($a0)
    sw      $s6,PIF_PROBE_BEFORE+12($a0)
    sw      $t2,PIF_PROBE_FIRST($a0)
    sw      $t3,PIF_PROBE_FIRST+4($a0)
    sw      $t4,PIF_PROBE_FIRST+8($a0)
    sw      $t5,PIF_PROBE_SECOND($a0)
    sw      $t6,PIF_PROBE_SECOND+4($a0)
    sw      $t7,PIF_PROBE_SECOND+8($a0)
    restore
.Ledge_end:
    .if .Ledge_end - accu_si_posted_edge_access > 0x400
    .error "PIF completion body exceeds its I-cache window"
    .endif
    .end accu_si_posted_edge_access
