#include "si_idle_descriptor_layout.h"
#include "si_serial_phase.inc"
#include "si_completion_edge.inc"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.360.si_idle_descriptor,"a",@progbits
    .balign 32
    .globl jid_image,jid_end,jid_offer,jid_load,jid_poll

/* a0 is the prefilled trace, a1 the physical destination, a2 the
   guarded DPC origin, and a3 the offset within a 96-clock PIF period. */
jid_image:
    daddiu  $sp,$sp,-64
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    lui     $s0,0xa480
    lui     $s1,0xa430
    li      $s2,0xbfc007f8
    move    $s3,$a2
    addiu   $s4,$a3,JID_GATE_CLOCKS
    ori     $s6,$zero,JID_LIMIT
    sw      $a1,0($s0)
    sync

    li      $t0,JID_CODE
    addiu   $t1,$t0,jid_end-jid_image
.Lcode:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lcode
     nop
    move    $t0,$a0
    addiu   $t1,$a0,JID_TRACE_BYTES
.Llive:
    lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,.Llive
     nop

    move    $a3,$zero
    li      $t9,JID_CODE
    addiu   $t9,$t9,.Lrunway-jid_image
    accu_count_phase_jump $s3
    .rept 5
    nop
    .endr
.Lrunway:
    b       .Lguard
     nop
.Lguard:
    si_count_taps $t3,$t4,$t5
    si_save_count JID_OPEN,$t3,$t4,$t5
    lw      $t2,0($s2)
    or      $t2,$t2,$zero
    si_count_taps $t3,$t4,$t5
    si_save_count JID_REFERENCE,$t3,$t4,$t5
    sw      $t2,JID_GUARD($a0)

    subu    $t0,$t4,$t3
    addiu   $t0,$t0,-1
    addu    $t0,$t0,$s4
    srl     $v0,$t0,1
    addu    $v0,$v0,$t3
    li      $a2,0x1fc007c0
    bal     .Lgate
     andi   $v1,$t0,1
    si_count_taps $t0,$t1,$t2
jid_offer:
    sw      $a2,4($s0)
    sync
    si_save_count JID_OFFER,$t0,$t1,$t2

    /* Advance the read offer separately. Keep the first poll on the
       same serial phase as the reference for every offer phase. */
    lw      $t3,JID_REFERENCE($a0)
    lw      $t4,JID_REFERENCE+4($a0)
    addiu   $v0,$t3,JID_POLL_CLOCKS/2
    subu    $v1,$t4,$t3
    addiu   $v1,$v1,-1
    move    $a1,$t0
    addiu   $a2,$a0,JID_EDGES
    bal     .Lgate
     nop
    si_count_taps $s3,$s4,$s5
    bal     .Ledges
     nop
    sw      $v1,JID_FIRST_POLL($a0)

    /* The two MMIO polling apertures can close at different phases.
       Start recovery at the same guard-relative phase after both. */
    sltu    $t0,$t5,$t6
    beqz    $t0,1f
     nop
    move    $t5,$t6
1:
    lw      $t0,JID_REFERENCE($a0)
    lw      $t1,JID_REFERENCE+4($a0)
    subu    $t5,$t5,$t0
    addiu   $t5,$t5,47
    li      $t2,48
    divu    $zero,$t5,$t2
    subu    $t1,$t1,$t0
    addiu   $v1,$t1,-1
    mflo    $t5
    addiu   $t5,$t5,JID_RECOVERY_LEAD
    sll     $t2,$t5,1
    addu    $t5,$t5,$t2
    sll     $t5,$t5,4
    bal     .Lgate
     addu   $v0,$t5,$t0
    si_count_taps $t0,$t1,$t2
jid_load:
    lw      $t3,0($s2)
    or      $t3,$t3,$zero
    si_count_taps $t4,$t5,$t6
    si_save_count JID_POLL,$s3,$s4,$s5
    si_save_count JID_LOAD_OPEN,$t0,$t1,$t2
    si_save_count JID_LOAD_CLOSE,$t4,$t5,$t6
    sw      $t3,JID_VALUE($a0)
    lw      $t0,0($s0)
    sw      $t0,JID_DRAM($a0)
    mfc0    $t0,$9
    sw      $zero,24($s0)
    sync
    lw      $t1,24($s0)
    lw      $t2,8($s1)
    mfc0    $t3,$9
    sw      $t0,JID_ACK($a0)
    sw      $t3,JID_ACK+4($a0)
    sw      $t1,JID_ACK+8($a0)
    sw      $t2,JID_ACK+12($a0)
    b       .Lreturn
     move   $v0,$zero

.Lgate:
    si_gate_count .Lbad
.Ledges:
    si_completion_edges .Lbad,0,jid_poll,$s6
.Lbad:
    ori     $v0,$zero,1
.Lreturn:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    jr      $ra
     daddiu $sp,$sp,64
    .balign 32
jid_end:
    .set pop
