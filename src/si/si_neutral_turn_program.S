#include "si_neutral_turn_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.99.si_neutral_turn,"a",@progbits
    .balign 32
    .globl snw_image, snw_end, snw_store, snw_read

#include "si_serial_phase.inc"

snw_image:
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
    sd      $fp,72($sp)
    lw      $s2,SNW_WRITE($a0)
    lw      $s3,SNW_READ($a0)
    lw      $s4,SNW_AGE($a0)
    lw      $s5,SNW_GAP($a0)
    lw      $s6,SNW_POSTED($a0)
    li      $t0,PWC_CODE
    addiu   $t1,$t0,snw_end-snw_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    lui     $s0,0xa480
    lui     $s1,0xa430
    lw      $t0,24($s0)
    lw      $t1,8($s1)
    sw      $t0,SNW_PRE_STATUS($a0)
    sw      $t1,SNW_PRE_MI($a0)
    andi    $t0,$t0,0x1003
    andi    $t1,$t1,2
    or      $t0,$t0,$t1
    bnez    $t0,.Lbad
     mfc0   $t3,$9
2:  mfc0    $t0,$9
    subu    $t0,$t0,$t3
    sltiu   $t0,$t0,PWC_REST
    bnez    $t0,2b
     nop

    /* Same prior dependent return and half-Count gate as PWC1.
       VR4300 UM §§4.6.7, 6.3.3 and 12.5.4. */
    li      $t3,0xbfc007c8
    lw      $t3,0($t3)
    or      $t3,$t3,$zero
    si_count_taps $t0,$t1,$t2
    si_save_count SNW_REFERENCE,$t0,$t1,$t2
    sw      $t3,SNW_REFERENCE_V($a0)
    subu    $t1,$t1,$t0
    addiu   $t1,$t1,-1
    addu    $t1,$t1,$s4
    srl     $v0,$t1,1
    addu    $v0,$v0,$t0
    bal     .Lgate
     andi   $v1,$t1,1
    si_count_taps $t4,$t5,$t6
snw_store:
    sw      $zero,0($s2)
    si_count_taps $t7,$t8,$t9
    beqz    $s3,.Lobserve
     nop

    /* This span contains only Count reads and warmed instructions. */
    addu    $v0,$t4,$s5
    subu    $v1,$t5,$t4
    bal     .Lgate
     addiu  $v1,$v1,-1
    si_count_taps $a1,$a2,$a3
snw_read:
    lw      $s7,0($s3)
    or      $s7,$s7,$zero
    si_count_taps $s2,$s3,$s4
    mfc0    $v0,$9
    lw      $v1,24($s0)
    mfc0    $k0,$9
    lw      $k1,8($s1)
    mfc0    $fp,$9
    si_save_count SNW_READ_OPEN,$a1,$a2,$a3
    si_save_count SNW_READ_CLOSE,$s2,$s3,$s4
    sw      $s7,SNW_READ_VALUE($a0)
    sw      $v0,SNW_POST($a0)
    sw      $v1,SNW_POST+4($a0)
    sw      $k0,SNW_POST+8($a0)
    sw      $k1,SNW_POST+12($a0)
    sw      $fp,SNW_POST+16($a0)

.Lobserve:
    /* On the poll-only path there have been no reads other than Count
       since SW. Preserve the first, last busy and first idle samples
       in registers. Defer MI access until this STATUS loop ends. */
    move    $s2,$zero
    move    $s3,$zero
    mfc0    $t0,$9
    lw      $t1,24($s0)
    mfc0    $t2,$9
    move    $a1,$t0
    move    $a2,$t1
    b       4f
     move   $a3,$t2
3:  mfc0    $t0,$9
    lw      $t1,24($s0)
    mfc0    $t2,$9
4:  andi    $v0,$t1,3
    beqz    $v0,5f
     subu   $v0,$t2,$t4
    move    $s2,$t0
    sltiu   $v0,$v0,8192
    bnez    $v0,3b
     move   $s3,$t1
5:  si_save_count SNW_OFFER,$t4,$t5,$t6
    si_save_count SNW_STORE_CLOSE,$t7,$t8,$t9
    si_save_count SNW_FIRST,$a1,$a2,$a3
    sw      $s2,SNW_BUSY($a0)
    sw      $s3,SNW_BUSY+4($a0)
    si_save_count SNW_IDLE,$t0,$t1,$t2
    andi    $t1,$t1,3
    bnez    $t1,.Lbad
     nop
    move    $s2,$zero
    move    $s3,$zero
6:  mfc0    $t0,$9
    lw      $t1,8($s1)
    mfc0    $t2,$9
    beqz    $s6,7f
     andi   $v0,$t1,2
    bnez    $v0,7f
     subu   $v0,$t2,$t4
    move    $s2,$t0
    sltiu   $v0,$v0,8192
    bnez    $v0,6b
     move   $s3,$t1
7:  si_save_count SNW_IRQ,$t0,$t1,$t2
    sw      $s2,SNW_IRQ_LOW($a0)
    sw      $s3,SNW_IRQ_LOW+4($a0)
    b       .Lreturn
     move   $v0,$zero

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
     addiu  $sp,$sp,80
    .balign 32
snw_end:
    .set pop
