#include "si_parser_rd64_layout.h"
#include "si_serial_phase.inc"
#include "si_completion_edge.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.350.si_parser_rd64,"a",@progbits
    .balign 32
    .globl si_parser_rd64_image,si_parser_rd64_end,si_parser_rd64_wr,si_parser_rd64_rd,si_parser_rd64_lw

    .macro prd_ack offset
    mfc0    $t0,$9
    sw      $zero,24($s0)
    sync
    lw      $t1,24($s0)
    lw      $t2,8($s1)
    mfc0    $t3,$9
    sw      $t0,\offset($a0)
    sw      $t3,\offset+4($a0)
    sw      $t1,\offset+8($a0)
    sw      $t2,\offset+12($a0)
    andi    $t1,$t1,0x1003
    andi    $t2,$t2,2
    or      $t1,$t1,$t2
    bnez    $t1,.Lbad
     nop
    .endm

/* a0: cached trace, a1/a2: physical source/destination, a3: Count
   age with PRD_LW_MODE set for the separate CPU-return control. */
si_parser_rd64_image:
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
    lui     $s0,0xa480
    lui     $s1,0xa430
    li      $s2,0xbfc007c0
    li      $fp,0x1fc007c0
    andi    $s5,$a3,0xffff
    move    $s6,$a2
    srl     $s7,$a3,16
    sw      $a1,0($s0)
    sync

    li      $t0,PUC_CODE
    addiu   $t1,$t0,si_parser_rd64_end-si_parser_rd64_image
.Lwarm_code:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm_code
     nop
    move    $t0,$a0
    addiu   $t1,$a0,PRD_TRACE_SIZE
.Lwarm_trace:
    lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,.Lwarm_trace
     nop

    mfc0    $t3,$9
.Lquiet:
    mfc0    $t0,$9
    subu    $t0,$t0,$t3
    sltiu   $t0,$t0,PRD_QUIET
    bnez    $t0,.Lquiet
     nop
    /* The same quiet PIF word as PPC1 anchors both offers. The
       Count triplets resolve the half-rate timer (VR4300 UM §6.3.3). */
    lw      $t3,56($s2)
    or      $t3,$t3,$zero
    si_count_taps $s3,$t1,$t2
    sw      $t3,PRD_GUARD($a0)
    si_save_count PRD_REFERENCE,$s3,$t1,$t2
    subu    $s4,$t1,$s3
    addiu   $s4,$s4,-1
    ori     $a3,$zero,1
    addiu   $v0,$s3,PRD_WR_GAP
    bal     .Lgate
     move   $v1,$s4
    si_count_taps $t0,$t1,$t2
si_parser_rd64_wr:
    sw      $fp,16($s0)
    sync
    si_save_count PRD_WR_OFFER,$t0,$t1,$t2
    move    $a1,$t0
    bal     .Ledges
     addiu  $a2,$a0,PRD_WR_EDGE
    ori     $a3,$zero,2
    prd_ack PRD_WR_ACK

    bnez    $s7,.Lread_gate
     nop
    sw      $s6,0($s0)
    sync
.Lread_gate:
    ori     $a3,$zero,3
    addu    $v0,$s3,$s5
    addiu   $v0,$v0,PRD_WR_GAP-1
    bal     .Lgate
     move   $v1,$s4
    bnez    $s7,.Lcpu
     nop
    si_count_taps $t0,$t1,$t2
si_parser_rd64_rd:
    sw      $fp,4($s0)
    sync
    si_save_count PRD_READ_OFFER,$t0,$t1,$t2
    move    $a1,$t0
    ori     $a3,$zero,4
    bal     .Ledges
     addiu  $a2,$a0,PRD_RD_EDGE
    ori     $a3,$zero,5
    prd_ack PRD_RD_ACK
    lw      $t0,0($s0)
    b       .Lsuccess
     sw     $t0,PRD_DRAM($a0)

.Lcpu:
    si_count_taps $t0,$t1,$t2
si_parser_rd64_lw:
    lw      $t3,56($s2)
    or      $t3,$t3,$zero
    si_count_taps $t4,$t5,$t6
    si_save_count PRD_READ_OFFER,$t0,$t1,$t2
    si_save_count PRD_LW_CLOSE,$t4,$t5,$t6
    sw      $t3,PRD_LW_VALUE($a0)
.Lsuccess:
    b       .Lreturn
     move   $v0,$zero

.Lgate:
    si_gate_count .Lbad
.Ledges:
    si_completion_edges .Lbad,PRD_LIMIT
.Lbad:
    move    $v0,$a3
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
si_parser_rd64_end:
    .set pop
