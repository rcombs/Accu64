#include "si_upload_successor_layout.h"
#include "si_posted_read.h"
#include "si_serial_phase.inc"
#include "si_completion_edge.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.3.si_upload_successor,"a",@progbits
    .balign 32
    .globl pus_image,pus_end,pus_first,pus_second,pus_read

/* a0 = cached trace, a1 = second operation (zero for SW), a2 =
   Count dwell from the projected half-period edge. Zero issues
   as soon as ACK and the common SI_DRAM setup have drained. */
pus_image:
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
    lui     $s0,0xa480
    lui     $s1,0xa430
    li      $s2,0xbfc007c0

    li      $t0,PUC_CODE
    addiu   $t1,$t0,pus_end-pus_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    move    $t0,$a0
    addiu   $t1,$a0,PUS_TRACE_BYTES
2:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,2b
     nop
    lw      $s7,PUS_SOURCE($a0)
    lw      $t0,24($s0)
    lw      $t1,8($s1)
    sw      $t0,PUS_PRE_STATUS($a0)
    sw      $t1,PUS_PRE_MI($a0)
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

    /* The quiet dependent guard is the serial phase reference
       used by PUC1 (VR4300 UM §§4.6.5 and 6.3.3). */
    lw      $t3,8($s2)
    or      $t3,$t3,$zero
    si_count_taps $s3,$t1,$t2
    si_save_count PUS_REFERENCE,$s3,$t1,$t2
    sw      $t3,PUS_GUARD($a0)
    subu    $s4,$t1,$s3
    addiu   $s4,$s4,-1
    li      $fp,0x1fc007c0
    addiu   $v0,$s3,PWC_UPLOAD_AT-3
    bal     .Lgate
     move   $v1,$s4
    si_count_taps $t3,$t4,$t5
pus_first:
    sw      $fp,16($s0)
    sync
    si_count_taps $t6,$t7,$t8
    si_save_count PUS_FIRST_OFFER,$t3,$t4,$t5
    si_save_count PUS_FIRST_RETURN,$t6,$t7,$t8
    move    $a1,$t3
    bal     .Ledges
     addiu  $a2,$a0,PUS_FIRST_EDGES
    bal     .Lack
     addiu  $a2,$a0,PUS_FIRST_ACK

    /* The lower joint bracket, allowing two Count of witness skew,
       selects the first possible half-period. This places the next
       gate. The retained upper bracket determines identifiability. */
    lw      $t3,PUS_FIRST_EDGES($a0)
    lw      $t4,PUS_FIRST_EDGES+8($a0)
    sltu    $t0,$t3,$t4
    beqz    $t0,6f
     nop
    move    $t3,$t4
6:
    subu    $t0,$t3,$s3
    addiu   $t0,$t0,PUC_EPOCH/2-3
    ori     $t1,$zero,PUC_EPOCH
    divu    $zero,$t0,$t1
    mfhi    $t1
    subu    $t0,$t0,$t1
    addu    $t0,$s3,$t0
    addiu   $t0,$t0,PUC_EPOCH/2
    sw      $t0,PUS_ANCHOR($a0)
    sw      $s7,0($s0)
    sync
    addiu   $t8,$s0,16
    move    $t9,$fp
    bnez    $s5,4f
     nop
    addiu   $t8,$s2,4
    li      $t9,SI_POSTED_TAG
4:  beqz    $s6,.Lsecond
     addu   $v0,$t0,$s6
    move    $v1,$s4
    bal     .Lgate
     addiu  $v0,$v0,-3
.Lsecond:
    si_count_taps $t3,$t4,$t5
pus_second:
    sw      $t9,0($t8)
    sync
    si_count_taps $t6,$t7,$t8
    si_save_count PUS_SECOND_OFFER,$t3,$t4,$t5
    si_save_count PUS_SECOND_RETURN,$t6,$t7,$t8
    move    $a1,$t3
    bal     .Ledges
     addiu  $a2,$a0,PUS_SECOND_EDGES

    /* Probe directly after both terminal brackets, with IRQ pending.
       No address/status probes run between dependent reads. */
    addiu   $t8,$a0,PUS_READS
    li      $t7,PUS_READ_COUNT
5:
pus_read:
    lw      $t6,4($s2)
    or      $t6,$t6,$zero
    si_count_taps $t3,$t4,$t5
    sw      $t3,0($t8)
    sw      $t4,4($t8)
    sw      $t5,8($t8)
    sw      $t6,12($t8)
    addiu   $t7,$t7,-1
    bnez    $t7,5b
     addiu  $t8,$t8,16
    bal     .Lack
     addiu  $a2,$a0,PUS_SECOND_ACK
    b       .Lreturn
     move   $v0,$zero

.Lack:
    mfc0    $t0,$9
    sw      $zero,24($s0)
    sync
    lw      $t1,24($s0)
    lw      $t2,8($s1)
    mfc0    $t3,$9
    sw      $t0,0($a2)
    sw      $t3,4($a2)
    sw      $t1,8($a2)
    sw      $t2,12($a2)
    andi    $t1,$t1,0x1003
    andi    $t2,$t2,2
    or      $t1,$t1,$t2
    bnez    $t1,.Lbad
     nop
    jr      $ra
     nop
.Ledges:
    si_completion_edges .Lbad
.Lgate:
    si_gate_count .Lbad
.Lbad:
    li      $v0,1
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
pus_end:
    .set pop
