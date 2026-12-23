#include "rdp_queued_refill_layout.h"
#ifdef QDR_SP_SCOPE
#include "rdp_qrv_sp_layout.h"
#endif

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_qdr_code, accu_qdr_end, accu_qdr_offer
#ifndef QDR_SP_SCOPE
    .globl accu_qdr_lw
#endif
    .globl accu_qdr_marker
accu_qdr_code:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    move    $s0,$a0
    move    $t0,$a1
    addiu   $t1,$a1,accu_qdr_end-accu_qdr_code
1:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    lw      $s2,QDR_DEMAND($s0)
    lw      $t0,QDR_SEED($s0)
    lw      $s4,QDR_COUNT($s0)
    addiu   $s3,$s0,QDR_SLOT
    move    $t2,$s3
    move    $t3,$s4
    beqz    $t3,3f
     nop
2:
    lw      $t1,0($t0)
    cache   0x05,0($t0)
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,16($t2)
    addiu   $t2,$t2,QDR_SLOT_BYTES
    addiu   $t3,$t3,-1
    bnez    $t3,2b
     addiu  $t0,$t0,16
3:
    /* Warm all output lines before the edge, with disjoint data indices. */
    lw      $t0,0($s0)
    lw      $t0,16($s0)
    lw      $t0,32($s0)
    lw      $t0,48($s0)
    lw      $t0,64($s0)
    lw      $t0,80($s0)
    lw      $t0,96($s0)
    lw      $t0,112($s0)
    lw      $t0,128($s0)
    lw      $t0,144($s0)
    lw      $t0,160($s0)
    lw      $t0,176($s0)

    lui     $t7,0xa440
    li      $t6,QDR_EDGE_LIMIT
    mfc0    $t5,$9
    mfc0    $t0,$9
    lw      $t2,16($t7)
4:
    mfc0    $t1,$9
    lw      $t3,16($t7)
    mfc0    $t4,$9
    andi    $t8,$t2,0x3fe
    xori    $t8,$t8,QDR_LINE-2
    bnez    $t8,5f
     andi   $t8,$t3,0x3fe
    xori    $t8,$t8,QDR_LINE
    beqz    $t8,6f
     nop
5:
    subu    $t8,$t4,$t5
    sltu    $t8,$t8,$t6
    move    $t2,$t3
    bnez    $t8,4b
     move   $t0,$t1
    b       .Lreturn
     nop
6:
    sw      $t2,QDR_EDGE($s0)
    sw      $t3,QDR_EDGE+4($s0)
    sw      $t0,QDR_EDGE+8($s0)
    sw      $t4,QDR_EDGE+12($s0)
    addiu   $s1,$t4,QDR_END_AGE
#ifdef QDR_HORIZONTAL_SCOPE
    /* One bracketed read in the beam-to-START interval with DP idle.
       Never access RI between END and the end of a scored visit. */
    lui     $t7,0xa470
    mfc0    $t8,$9
    lw      $t9,16($t7)
    mfc0    $t6,$9
    sw      $t8,QDR_SLOT+2*QDR_SLOT_BYTES($s0)
    sw      $t9,QDR_SLOT+2*QDR_SLOT_BYTES+4($s0)
    sw      $t6,QDR_SLOT+2*QDR_SLOT_BYTES+8($s0)
#endif
    lw      $t0,QDR_START($s0)
    lw      $t1,QDR_END($s0)
    lui     $t7,0xa410
    sw      $t0,0($t7)
    sync
7:
    mfc0    $t0,$9
    subu    $t2,$t0,$s1
    bltz    $t2,7b
     nop
    mfc0    $t0,$9
accu_qdr_offer:
    sw      $t1,4($t7)
    sync
    mfc0    $s5,$9
    sw      $t0,QDR_OFFER($s0)
    sw      $s5,QDR_OFFER+4($s0)
    lw      $s1,QDR_AGE($s0)
    lw      $s6,QDR_PORT($s0)
    lw      $s7,QDR_MODE($s0)
    addu    $s1,$s1,$s5
#ifdef QDR_SP_SCOPE
#include "rdp_qrv_sp_sampler.inc"
#else
    beqz    $s4,.Lobserve
     nop

.Ltap:
    mfc0    $t0,$9
    subu    $t1,$t0,$s1
    bltz    $t1,.Ltap
     nop
    .balign 8
    mfc0    $t0,$9
accu_qdr_lw:
    lw      $t1,0($s2)
    xori    $t2,$t1,0xffff
    mfc0    $t3,$9
    sw      $s1,0($s3)
    sw      $t0,4($s3)
    sw      $t3,8($s3)
    sw      $t2,12($s3)
    cache   0x05,0($s2)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,20($s3)
    addiu   $s2,$s2,16
    addiu   $s3,$s3,QDR_SLOT_BYTES
    addiu   $s4,$s4,-1
    bnez    $s4,.Ltap
     addiu  $s1,$s1,QDR_STEP

.Lobserve:
#ifdef QDR_STORE_SCOPE
    ori     $t0,$zero,QDR_STORE
    beq     $s7,$t0,.Lstore
     ori    $t0,$zero,QDR_STORE_READ
    beq     $s7,$t0,.Lstore
     ori    $t0,$zero,QDR_DRY
    beq     $s7,$t0,.Ldry
     nop
#endif
    beqz    $s7,.Lsettle
     ori    $t0,$zero,QDR_MARKER
    beq     $s7,$t0,.Lmarker
     ori    $t0,$zero,QDR_FETCH
    beq     $s7,$t0,.Lfetch
     nop

    lw      $t7,QDR_MATCH($s0)
    ori     $t6,$zero,QDR_IRQ
    li      $t5,QDR_STOP_AGE
    addu    $t5,$t5,$s5
.Lpoll:
    mfc0    $t0,$9
    subu    $t3,$t0,$t5
    bgez    $t3,.Ldone
     subu   $t3,$t0,$s1
    bltz    $t3,.Lpoll
     nop
    mfc0    $t0,$9
    lw      $t1,0($s6)
    mfc0    $t2,$9
    move    $t3,$t1
    bne     $s7,$t6,8f
     nop
    andi    $t3,$t1,0x20
8:
    beq     $t3,$t7,.Lfirst
     addiu  $s1,$t0,QDR_POLL_STEP
    sw      $t0,QDR_LAST($s0)
    sw      $t1,QDR_LAST+4($s0)
    b       .Lpoll
     sw     $t2,QDR_LAST+8($s0)

.Lmarker:
    mfc0    $t0,$9
    subu    $t3,$t0,$s1
    bltz    $t3,.Lmarker
     nop
    mfc0    $t0,$9
accu_qdr_marker:
    lhu     $t1,0($s6)
    b       .Lfirst
     mfc0   $t2,$9
.Lfetch:
    mfc0    $t0,$9
    subu    $t3,$t0,$s1
    bltz    $t3,.Lfetch
     nop
    mfc0    $t0,$9
    lw      $t1,0($s6)
    mfc0    $t2,$9
#ifdef QDR_STORE_SCOPE
    b       .Lfirst
     nop
.Lstore:
    mfc0    $t0,$9
    subu    $t3,$t0,$s1
    bltz    $t3,.Lstore
     nop
    mfc0    $t0,$9
accu_span_store:
    sw      $s2,0($s6)
    mfc0    $t2,$9
    /* VR4300 User's Manual §4.9 and the SYNC entry. The post-SYNC stamp
       preserves the instruction slot and does not prove write drain. */
    sync
    mfc0    $t3,$9
    sw      $t3,QDR_SLOT($s0)
    ori     $t4,$zero,QDR_STORE_READ
    bne     $s7,$t4,.Lfirst
     move   $t1,$s2
    mfc0    $t3,$9
    lw      $t4,0($s6)
    mfc0    $t5,$9
    sw      $t3,QDR_SLOT+QDR_SLOT_BYTES($s0)
    sw      $t4,QDR_SLOT+QDR_SLOT_BYTES+4($s0)
    b       .Lfirst
     sw     $t5,QDR_SLOT+QDR_SLOT_BYTES+8($s0)
.Ldry:
    mfc0    $t0,$9
    subu    $t3,$t0,$s1
    bltz    $t3,.Ldry
     nop
    mfc0    $t0,$9
    nop
    mfc0    $t2,$9
    move    $t1,$zero
#endif
.Lfirst:
    sw      $t0,QDR_FIRST($s0)
    sw      $t1,QDR_FIRST+4($s0)
    sw      $t2,QDR_FIRST+8($s0)
.Lsettle:
    li      $s1,QDR_STOP_AGE
    addu    $s1,$s1,$s5
9:
    mfc0    $t0,$9
    subu    $t1,$t0,$s1
    bltz    $t1,9b
     nop
.Ldone:
    sw      $t0,QDR_DONE($s0)
#endif
.Lreturn:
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
    .balign 32
accu_qdr_end:
    .set pop
