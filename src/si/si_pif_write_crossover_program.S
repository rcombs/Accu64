#include "si_pif_write_crossover_layout.h"
#include "si_posted_read.h"

    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.4.si_pif_write_crossover,"a",@progbits
    .balign 32
    .globl pxr_image,pxr_store,pxr_poll,pxr_end
#include "si_serial_phase.inc"

/* a0 = trace, a1 = offer stamp offset in CPU clocks, a2 = WR64B,
   a3 = stagger. The caller sets SI_DRAM and verifies ownership. */
pxr_image:
    addiu   $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    li      $t0,PWC_CODE
    addiu   $t1,$t0,pxr_end-pxr_image
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop

    lui     $s0,0xa480
    lui     $s1,0xa430
    li      $t9,0xbfc007c0
    li      $s3,SI_POSTED_TAG
    beqz    $a2,.Lrest_time
     addiu  $s2,$t9,4
    addiu   $s2,$s0,16
    li      $s3,0x1fc007c0
.Lrest_time:
    mfc0    $t2,$9
.Lrest:
    mfc0    $t0,$9
    subu    $t0,$t0,$t2
    sltiu   $t0,$t0,PWC_REST
    bnez    $t0,.Lrest
     nop

    /* Observe a rising BANK edge on the forward visit and a falling
       edge on the return. Refresh stays enabled. The edge brackets
       the RI starting state before the PIF read supplies serial phase. */
    lui     $a2,0xa470
    mfc0    $t6,$9
    move    $t7,$t6
    lw      $t5,16($a2)
    srl     $t5,$t5,16
    andi    $t5,$t5,1
.Lbank:
    mfc0    $t0,$9
    lw      $t1,16($a2)
    srl     $t1,$t1,16
    andi    $t1,$t1,1
    mfc0    $t2,$9
    beq     $t1,$t5,.Lbank_next
     nop
    bne     $t1,$a3,.Lbank_done
     nop
.Lbank_next:
    move    $t5,$t1
    move    $t7,$t0
    /* Let RI service refresh between BANK observations. */
    .rept 32
    nop
    .endr
    subu    $t2,$t2,$t6
    sltiu   $t2,$t2,16384
    bnez    $t2,.Lbank
     nop
    b       .Lbad
     nop
.Lbank_done:
    sw      $t7,PXR_BANK($a0)
    sw      $t2,PXR_BANK+4($a0)
    sw      $t1,PXR_BANK+8($a0)

    /* Same dependent guard read as PWC1. Reference, gate, issue and
       both polling paths stay in the prefilled image. No trace or
       stack writes occur between the guard and terminal observations. */
    lw      $s7,8($t9)
    or      $s7,$s7,$zero
    si_count_taps $s4,$s5,$s6
    subu    $t0,$s5,$s4
    addiu   $t0,$t0,-1
    addu    $t0,$t0,$a1
    srl     $v0,$t0,1
    addu    $v0,$v0,$s4
    bal     .Lgate
     andi   $v1,$t0,1

    si_count_taps $t4,$t5,$t6
pxr_store:
    sw      $s3,0($s2)
    si_count_taps $t7,$t8,$t9

    /* The reciprocal visit shifts the detector, keeping the write
       opening fixed. Each status and MI read has its own bracket. */
    beqz    $a3,.Lfirst
     nop
    /* One setup clock, thirteen branch/delay-slot pairs, one NOP. */
    li      $t0,12
1:  bnez    $t0,1b
     addiu  $t0,$t0,-1
    nop
.Lfirst:
    mfc0    $ra,$9
    lw      $a3,24($s0)
    /* Capture the early BUSY witness, then leave the register bus idle
       during service. The earliest graded direct and DMA edges are
       later than these offer-relative starts in both traversals. */
    srl     $t0,$s2,16
    ori     $t1,$zero,0xa480
    beq     $t0,$t1,.Lquiet
     li     $v0,1900
    li      $v0,640
.Lquiet:
    mfc0    $t0,$9
    subu    $t0,$t0,$t4
    sltu    $t0,$t0,$v0
    bnez    $t0,.Lquiet
     nop
    move    $s2,$zero
    move    $s3,$zero
    move    $a1,$zero
    move    $a2,$zero
    .balign 32
pxr_poll:
    mfc0    $t0,$9
    lw      $t1,24($s0)
    andi    $v0,$t1,3
    mfc0    $t2,$9
    lw      $t3,8($s1)
    or      $t3,$t3,$zero
    mfc0    $v1,$9
    bnez    $s3,.Lmi
     nop
    bnez    $v0,.Lbusy
     nop
    b       .Lmi
     subu   $s3,$t2,$s4
.Lbusy:
    subu    $s2,$t0,$s4
.Lmi:
    bnez    $a2,.Ldone_check
     andi   $v0,$t3,2
    beqz    $v0,.Lclear
     nop
    b       .Ldone_check
     subu   $a2,$v1,$s4
.Lclear:
    subu    $a1,$t2,$s4
.Ldone_check:
    beqz    $s3,.Ldeadline
     nop
    bnez    $a2,.Lpublish
     nop
.Ldeadline:
    subu    $v0,$v1,$t4
    sltiu   $v0,$v0,8192
    bnez    $v0,pxr_poll
     nop
.Lpublish:
    si_save_count PXR_REFERENCE,$s4,$s5,$s6
    si_save_count PXR_OFFER,$t4,$t5,$t6
    si_save_count PXR_CLOSE,$t7,$t8,$t9
    sw      $s7,PXR_GUARD($a0)
    sw      $a3,PXR_FIRST_STATUS($a0)
    sw      $ra,PXR_FIRST_LO($a0)
    sw      $s2,PXR_IDLE($a0)
    sw      $s3,PXR_IDLE+4($a0)
    sw      $a1,PXR_IRQ($a0)
    sw      $a2,PXR_IRQ+4($a0)
    sw      $t1,PXR_DONE_STATUS($a0)
    sw      $t3,PXR_DONE_MI($a0)
    b       .Lreturn
     move   $v0,$zero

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
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32
pxr_end:
