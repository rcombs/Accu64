#include "si_upload_read_layout.h"
#include "si_posted_read.h"
#include "si_serial_phase.inc"
#include "si_completion_edge.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.3.si_upload_read,"a",@progbits
    .balign 32
    .globl pur_image,pur_end,pur_read

/* a0: cached trace, a1: predecessor, a2: dwell in Count,
   a3: opening CPU phase relative to the quiet PIF reply. */
pur_image:
    daddiu  $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    sd      $fp,72($sp)
    move    $s5,$a1
    move    $s6,$a2
    move    $s7,$a3
    lui     $s0,0xa480
    lui     $s1,0xa430
    lui     $s2,0xbfc0

    li      $t0,PUC_CODE
    addiu   $t1,$t0,pur_end-pur_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    move    $t0,$a0
    addiu   $t1,$a0,PUR_TRACE_BYTES
2:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,2b
     nop

    lw      $t0,24($s0)
    lw      $t1,8($s1)
    sw      $t0,PUR_PRE_STATUS($a0)
    sw      $t1,PUR_PRE_MI($a0)
    andi    $t0,$t0,0x1003
    andi    $t1,$t1,2
    or      $t0,$t0,$t1
    bnez    $t0,.Lbad
     mfc0   $t3,$9
3:  mfc0    $t0,$9
    subu    $t0,$t0,$t3
    sltiu   $t0,$t0,PWC_REST
    bnez    $t0,3b
     nop

    /* The quiet read fixes the PIF phase without writing Count. */
    lw      $t3,0x7c8($s2)
    or      $t3,$t3,$zero
    si_count_taps $s3,$t1,$t2
    si_save_count PUR_REFERENCE,$s3,$t1,$t2
    sw      $t3,PUR_REFERENCE_VALUE($a0)
    subu    $s4,$t1,$s3
    addiu   $s4,$s4,-1

    addiu   $fp,$s3,PWC_UPLOAD_AT
    xori    $t0,$s5,PUR_REST
    beqz    $t0,.Lschedule
     nop
    bnez    $s5,.Lstore
     nop
    addiu   $t8,$s0,16
    li      $t9,0x1fc007c0
    b       .Lwrite
     nop
.Lstore:
    addiu   $t8,$s2,0x7c4
    li      $t9,SI_POSTED_TAG
.Lwrite:
    addiu   $v0,$fp,-3
    bal     .Lgate
     move   $v1,$s4
    si_count_taps $t4,$t5,$t6
    sw      $t9,0($t8)
    si_count_taps $t0,$t1,$t2
    si_save_count PUR_WRITE_OPEN,$t4,$t5,$t6
    si_save_count PUR_WRITE_CLOSE,$t0,$t1,$t2
    move    $a1,$t4
    bal     .Ledges
     addiu  $a2,$a0,PUR_EDGES
    subu    $t0,$t6,$t5
    bltz    $t0,4f
     move   $fp,$t5
    move    $fp,$t6
4:
    mfc0    $t0,$9
    sw      $zero,24($s0)
    sync
    lw      $t1,24($s0)
    lw      $t2,8($s1)
    mfc0    $t3,$9
    sw      $t0,PUR_ACK($a0)
    sw      $t3,PUR_ACK+4($a0)
    sw      $t1,PUR_ACK+8($a0)
    sw      $t2,PUR_ACK+12($a0)
    andi    $t1,$t1,0x1003
    andi    $t2,$t2,2
    or      $t1,$t1,$t2
    bnez    $t1,.Lbad
     sync

.Lschedule:
    /* Use the later completion upper tap. The zero-dwell arm uses
       the first phase reachable after ACK with room for the gate. */
    addu    $t2,$fp,$s6
    mfc0    $t0,$9
    addiu   $t0,$t0,PUR_GATE_LEAD
    subu    $t1,$t2,$t0
    bgez    $t1,5f
     nop
    move    $t2,$t0
5:  subu    $t0,$t2,$s3
    ori     $t1,$zero,PUC_EPOCH
    divu    $zero,$t0,$t1
    mfhi    $t0
    subu    $v0,$t2,$t0
    addu    $t0,$s4,$s7
    andi    $v1,$t0,1
    srl     $t0,$t0,1
    addu    $v0,$v0,$t0
    subu    $t0,$v0,$t2
    bgez    $t0,6f
     nop
    addiu   $v0,$v0,PUC_EPOCH
6:  sw      $v0,PUR_GATE($a0)
    sw      $v1,PUR_GATE_HALF($a0)
    bal     .Lgate
     addiu  $v0,$v0,-3

    /* Every predecessor reaches this same LW and dependent OR. */
    si_count_taps $t0,$t1,$t2
pur_read:
    lw      $t3,0x7c4($s2)
    or      $t3,$t3,$zero
    si_count_taps $t4,$t5,$t6
    si_save_count PUR_READ_OPEN,$t0,$t1,$t2
    si_save_count PUR_READ_CLOSE,$t4,$t5,$t6
    sw      $t3,PUR_READ_VALUE($a0)
    lw      $t0,24($s0)
    lw      $t1,8($s1)
    sw      $t0,PUR_POST_STATUS($a0)
    sw      $t1,PUR_POST_MI($a0)
    b       .Lreturn
     move   $v0,$zero

.Ledges:
    si_completion_edges .Lbad
.Lgate:
    si_gate_count .Lbad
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
    ld      $s7,64($sp)
    ld      $fp,72($sp)
    jr      $ra
     daddiu $sp,$sp,80
    .balign 32
pur_end:
    .set pop
