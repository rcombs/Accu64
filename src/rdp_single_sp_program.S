#include "rdp_single_sp_layout.h"

    .set noreorder
    .set noat
    .set mips3
    .section .rodata.accu64.after_scopes.final.64.rdp_single_sp,"a",@progbits
    .balign 32
    .globl accu_rdp_single_sp, accu_rdp_single_sp_end

/* Service the next scheduled write before polling the one observation
   address. Keep the edge and previous sample in registers. */
accu_rdp_single_sp:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    beqz    $a1,.Linit
     move   $s0,$a0
    move    $s7,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,accu_rdp_single_sp-1b
    addiu   $t1,$t0,accu_rdp_single_sp_end-accu_rdp_single_sp
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    b       .Lrestore
     move   $ra,$s7

.Linit:
    move    $s7,$ra
    lw      $s1,SSP_READ_ADDRESS($s0)
    lw      $s2,SSP_READ_MODE($s0)
    lw      $s3,SSP_EXPECTED($s0)
    lw      $s4,SSP_OPEN($s0)
    lw      $s5,SSP_LIMIT($s0)
    lw      $a0,SSP_UPPER($s0)
    addiu   $s6,$s0,SSP_WRITES
    move    $t8,$s0
    addiu   $t9,$s0,SSP_READ_ADDRESS
    move    $v0,$zero            /* Previous negative sample. */
    move    $v1,$zero
    move    $a3,$zero
    move    $a1,$zero            /* First and successful reads. */
    move    $a2,$zero
    lw      $t5,0($t8)
    lw      $t6,4($t8)
    lw      $t7,8($t8)

.Lloop:
    mfc0    $t0,$9
    beq     $t8,$t9,.Lpoll
     subu   $t1,$t0,$t5
    bltz    $t1,.Lpoll
     nop
    mfc0    $t0,$9
    sw      $t7,0($t6)
    sync
    mfc0    $t2,$9
    sw      $t0,0($s6)
    sw      $t2,4($s6)
    addiu   $t8,$t8,12
    addiu   $s6,$s6,8
    beq     $t8,$t9,.Lloop
     lw     $t5,0($t8)
    lw      $t6,4($t8)
    b       .Lloop
     lw     $t7,8($t8)

.Lpoll:
    /* Keep a load already in flight from owning the next offer slot. */
    beq     $t8,$t9,.Lready
     subu   $t3,$t5,$t0
    sltiu   $t3,$t3,32
    bnez    $t3,.Lloop
     nop
.Lready:
    beqz    $a2,.Ltime
     subu   $t1,$t0,$s4
    beq     $t8,$t9,.Lreturn
     nop
    b       .Lloop
     nop
.Ltime:
    subu    $t2,$t0,$s5
    bgez    $t2,.Lreturn
     nop
    bltz    $t1,.Lloop
     addiu  $t1,$s2,-SSP_PIXEL
    beqz    $t1,.Lpixel
     addiu  $t1,$s2,-SSP_PIXEL_ONCE
    beqz    $t1,.Lpixel
     nop
    mfc0    $t0,$9
    lw      $t1,0($s1)
    b       .Lcheck
     mfc0   $t2,$9
.Lpixel:
    mfc0    $t0,$9
    lhu     $t1,0($s1)
    mfc0    $t2,$9

.Lcheck:
    addiu   $s4,$t2,12           /* Leave time between consecutive reads. */
    bnez    $a1,3f
     nop
    sw      $t0,SSP_FIRST($s0)
    sw      $t1,SSP_FIRST+4($s0)
    sw      $t2,SSP_FIRST+8($s0)
    addiu   $a1,$zero,1
3:  beqz    $s2,.Lthreshold
     addiu  $t3,$s2,-SSP_PIXEL
    beqz    $t3,.Lchanged
     addiu  $t3,$s2,-SSP_NONZERO
    beqz    $t3,.Lbits
     addiu  $t3,$s2,-SSP_IDLE
    bnez    $t3,.Lfound
     nop
    beqz    $t1,.Lfound
     nop
    b       .Lbefore
     nop
.Lthreshold:
    sltu    $t3,$t1,$s3
    sltu    $t4,$a0,$t1
    or      $t3,$t3,$t4
    beqz    $t3,.Lfound
     nop
    b       .Lbefore
     nop
.Lchanged:
    bne     $t1,$s3,.Lfound
     nop
    b       .Lbefore
     nop
.Lbits:
    and     $t3,$t1,$s3
    bnez    $t3,.Lfound
     nop
.Lbefore:
    move    $v0,$t0
    move    $v1,$t1
    move    $a3,$t2
    b       .Lloop
     nop
.Lfound:
    sw      $t0,SSP_AFTER($s0)
    sw      $t1,SSP_AFTER+4($s0)
    sw      $t2,SSP_AFTER+8($s0)
    b       .Lloop
     addiu  $a2,$zero,1
.Lreturn:
    sw      $v0,SSP_BEFORE($s0)
    sw      $v1,SSP_BEFORE+4($s0)
    sw      $a3,SSP_BEFORE+8($s0)
    move    $ra,$s7
.Lrestore:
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
accu_rdp_single_sp_end:
