#include "pi_dma_count_layout.h"
#include "pi_pbus_collision_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.pi_dma_count,"a",@progbits
    .balign 32
    .globl pcd_image, pcd_end, pcd_offer, pcd_write, pcd_read

    .macro stamp a,b,c
    mfc0    \a,$9
    nop
    nop
    mfc0    \b,$9
    nop
    nop
    nop
    nop
    mfc0    \c,$9
    .endm
    .macro record field,a,b,c
    sw      \a,\field($s0)
    sw      \b,\field+4($s0)
    sw      \c,\field+8($s0)
    .endm

pcd_image:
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
    move    $s0,$a0
    lw      $s1,PCD_ORIGIN($s0)
    lw      $s2,PCD_COMPLETED($s0)
    lui     $s3,0xa410
    lui     $s4,0xa460
    lw      $s5,PCD_TARGET($s0)
    lw      $s6,PCD_TURNS($s0)
    lw      $s7,PCD_DELTA($s0)
    /* Keep the active schedule in registers; warm the image and
       every ledger line before the last RDRAM primer and BANK edge. */
    bal     1f
     nop
1:  addiu   $t0,$ra,pcd_image-1b
    addiu   $t1,$t0,pcd_end-pcd_image
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    move    $t0,$s0
    addiu   $t1,$s0,PCD_BYTES
3:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,3b
     nop
    sync

    sru_refresh_poll
    beqz    $v1,.Lreturn
     nop
    sw      $v0,PCD_BANK_LO($s0)
    sw      $t7,PCD_BANK_HI($s0)
    lw      $t2,16($t9)
    sw      $t2,PCD_BANK($s0)
    addiu   $t7,$t7,PBC_LEAD
4:  mfc0    $t2,$9
    subu    $t2,$t2,$t7
    bltz    $t2,4b
     nop
    lw      $t0,PCD_PRIMER($s0)
    lw      $t0,0($t0)
    or      $t0,$t0,$zero
    lw      $t3,16($s3)
    mfc0    $t4,$9
    sw      $t3,PCD_START_CLOCK($s0)
    sw      $t4,PCD_START_COUNT($s0)
    lw      $a3,PCD_PHASE($s0)
    ori     $a1,$zero,PBC_BYTES-1
    bal     5f
     nop
5:  addiu   $t9,$ra,.Lrunway-5b+20
    accu_count_phase_jump $s1
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Loffer
     nop
.Loffer:
    stamp   $t0,$t1,$t2
pcd_offer:
    sw      $a1,12($s4)
    sync
    lw      $t3,16($s3)
    record  PCD_OFFER,$t0,$t1,$t2
    sw      $t3,PCD_LAUNCH_CLOCK($s0)
    beqz    $s2,.Lservice
     nop
    bal     .Lirq
     nop
    b       .Lchange_call
     nop
.Lservice:
    ori     $t2,$zero,192
6:  addiu   $t2,$t2,-1
    bnez    $t2,6b
     nop
.Lchange_call:
    bal     .Lchange
     nop
    beqz    $s6,.Lcut
     nop
7:  addiu   $s6,$s6,-1
    bnez    $s6,7b
     nop
.Lcut:
    lw      $t6,16($s3)
    stamp   $t0,$t1,$t2
pcd_read:
    lw      $t7,0($s5)
    or      $t7,$t7,$zero
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    lw      $t8,16($s3)
    record  PCD_OPEN,$t0,$t1,$t2
    record  PCD_CLOSE,$t3,$t4,$t5
    sw      $t6,PCD_CUT_CLOCK($s0)
    sw      $t7,PCD_VALUE($s0)
    sw      $t8,PCD_CUT_AFTER_CLOCK($s0)
    bnez    $s2,.Lrepair
     nop
    bal     .Lirq
     nop
.Lrepair:
    lw      $t2,16($s3)
    mfc0    $t0,$9
    beqz    $s7,.Lrestored
     sw     $t2,PCD_FINAL_CLOCK($s0)
    nop
    /* Restore the previous Count epoch after the independent IRQ poll. */
    subu    $t1,$t0,$s7
    addiu   $t1,$t1,4
    mtc0    $t1,$9
    nop
    nop
    nop
.Lrestored:
    mfc0    $t1,$9
    sw      $t1,PCD_FINAL_COUNT($s0)
    ori     $v0,$zero,1
    sw      $v0,PCD_DONE($s0)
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

.Lchange:
    lw      $t4,16($s3)
    mfc0    $t0,$9
    nop
    nop
    nop
    addu    $t1,$t0,$s7
    /* VR4300 User's Manual §6.3.3. Three independent slots before
       the adder and after MTC0 settle the CP0 interlocks. */
pcd_write:
    mtc0    $t1,$9
    nop
    nop
    nop
    mfc0    $t2,$9
    lw      $t5,16($s3)
    sw      $t4,PCD_CHANGE_CLOCK($s0)
    sw      $t5,PCD_CHANGE_AFTER_CLOCK($s0)
    sw      $t0,PCD_BEFORE_COUNT($s0)
    sw      $t1,PCD_SEED($s0)
    jr      $ra
     sw     $t2,PCD_AFTER_COUNT($s0)

.Lirq:
    /* MI unmasks PI alone. Cause polling leaves RCP traffic quiet
       and expires after a fixed instruction budget in either epoch. */
    ori     $t2,$zero,4096
8:  mfc0    $t3,$13
    andi    $t3,$t3,0x0400
    bnez    $t3,9f
     addiu  $t2,$t2,-1
    bnez    $t2,8b
     nop
9:  lw      $t4,16($s3)
    sw      $t4,PCD_IRQ_CLOCK($s0)
    sw      $t2,PCD_IRQ_POLLS($s0)
    jr      $ra
     sw     $t3,PCD_IRQ_CAUSE($s0)
    .balign 32,0
pcd_end:
    .set pop
