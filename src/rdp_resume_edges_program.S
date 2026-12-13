#include "rdp_resume_edges_layout.h"

    .section .text.accu64.after_scopes.final.10.rdp_resume_edges_program,"ax",@progbits
    .set noreorder
    .set noat
    .balign 32
    .globl accu_rdp_resume_edges, accu_rdp_resume_edges_end
    .globl accu_rdp_resume_status_before, accu_rdp_resume_mi, accu_rdp_resume_status_after

    .macro track_busy value, lo, hi
    andi    $v0,\value,0x40
    beqz    $v0,.Lidle\@
     nop
    move    $s7,\lo
    b       .Ltracked\@
     move   $t7,$zero
.Lidle\@:
    bnez    $t7,.Ltracked\@
     nop
    move    $t7,\hi
.Ltracked\@:
    .endm

/* a0: report; a1: absolute Count deadline; a2: relative poll phase.
   Retain the last IRQ-negative and first IRQ-positive triplets, plus
   the last busy opening and first idle return. Report the Count that
   ends the opening delay before the first triplet. */
accu_rdp_resume_edges:
    addiu   $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $s8,64($sp)
    sd      $ra,72($sp)
    bgezal  $zero,1f
     nop
1:  addiu   $t0,$ra,.Ltimed-1b
    addiu   $t1,$ra,accu_rdp_resume_edges_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    lui     $t8,0xa410
    lui     $t9,0xa430
    move    $s0,$zero
    move    $s1,$zero
    move    $s2,$zero
    move    $s3,$zero
    move    $s4,$zero
    move    $s5,$zero
    move    $s6,$zero
    move    $s7,$zero
    move    $t7,$zero
    .balign 32
.Ltimed:
    mfc0    $s8,$9
    addu    $a2,$s8,$a2
.Lphase:
    mfc0    $v0,$9
    subu    $v1,$v0,$a2
    bltz    $v1,.Lphase
     move   $s8,$v0
    .balign 32
.Lpoll:
    mfc0    $t0,$9
accu_rdp_resume_status_before:
    lw      $t1,12($t8)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
accu_rdp_resume_mi:
    lw      $t3,8($t9)
    or      $t3,$t3,$zero
    mfc0    $t4,$9
accu_rdp_resume_status_after:
    lw      $t5,12($t8)
    or      $t5,$t5,$zero
    mfc0    $t6,$9
    track_busy $t1,$t0,$t2
    track_busy $t5,$t4,$t6
    andi    $v0,$t3,0x20
    bnez    $v0,.Lafter_irq
     nop
    move    $s0,$t0
    move    $s1,$t1
    move    $s2,$t2
    move    $s3,$t3
    move    $s4,$t4
    move    $s5,$t5
    move    $s6,$t6
    subu    $v0,$t6,$a1
    bltz    $v0,.Lpoll
     nop
    move    $t0,$zero
    move    $t1,$zero
    move    $t2,$zero
    move    $t3,$zero
    move    $t4,$zero
    move    $t5,$zero
    b       .Lwrite
     move   $t6,$zero

.Lafter_irq:
    andi    $v0,$t5,0x40
    beqz    $v0,.Lwrite
     nop
.Lpost:
    mfc0    $a2,$9
    lw      $v0,12($t8)
    or      $v0,$v0,$zero
    mfc0    $a3,$9
    track_busy $v0,$a2,$a3
    bnez    $t7,.Lwrite
     subu   $v1,$a3,$a1
    bltz    $v1,.Lpost
     nop
.Lwrite:
    sw      $s8,RESUME_EDGE_OPEN($a0)
    sw      $s7,RESUME_EDGE_LAST_BUSY($a0)
    sw      $t7,RESUME_EDGE_IDLE($a0)
    sw      $s0,RESUME_EDGE_BEFORE($a0)
    sw      $s1,RESUME_EDGE_BEFORE+4($a0)
    sw      $s2,RESUME_EDGE_BEFORE+8($a0)
    sw      $s3,RESUME_EDGE_BEFORE+12($a0)
    sw      $s4,RESUME_EDGE_BEFORE+16($a0)
    sw      $s5,RESUME_EDGE_BEFORE+20($a0)
    sw      $s6,RESUME_EDGE_BEFORE+24($a0)
    sw      $t0,RESUME_EDGE_IRQ($a0)
    sw      $t1,RESUME_EDGE_IRQ+4($a0)
    sw      $t2,RESUME_EDGE_IRQ+8($a0)
    sw      $t3,RESUME_EDGE_IRQ+12($a0)
    sw      $t4,RESUME_EDGE_IRQ+16($a0)
    sw      $t5,RESUME_EDGE_IRQ+20($a0)
    sw      $t6,RESUME_EDGE_IRQ+24($a0)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $s8,64($sp)
    ld      $ra,72($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32
accu_rdp_resume_edges_end:
