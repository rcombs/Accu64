#include "sp_long_read_layout.h"
#include "rdram/sru_refresh_poll.inc"

    .section .rodata.sp_long_read_image,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl accu_lrp_image, accu_lrp_image_end, accu_lrp_issue_pc, accu_lrp_tap_pc

accu_lrp_image:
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
    lw      $a1,LRP_DESC($s0)
    lw      $s1,LRP_REGISTER($s0)
    lw      $s2,LRP_PERIOD($s0)
    lw      $s3,LRP_LIMIT($s0)
    lw      $s4,LRP_MASK($s0)
    lw      $s5,LRP_EXPECTED($s0)
    lw      $s6,LRP_START($s0)
    li      $t9,LRP_CODE
    addiu   $t1,$t9,accu_lrp_image_end-accu_lrp_image
1:  cache   0x14,0($t9)
    addiu   $t9,$t9,32
    bne     $t9,$t1,1b
     nop

    /* Finish warming before the rising BANK witness. Refresh stays enabled.
       Neither RI traffic nor sample stores occur during the transfer. */
    sru_refresh_poll 4096
    move    $a2,$v0
    move    $a3,$t7
    beqz    $v1,.Lrestore
     nop
    addiu   $t8,$t7,LRP_START_AGE
    li      $t9,0xa4040000
    move    $t1,$zero
    move    $t2,$zero
    move    $t3,$zero
2:  mfc0    $t0,$9
    subu    $t0,$t0,$t8
    bltz    $t0,2b
     nop
    /* VR4300 User's Manual §6.3.3. Count advances once per two CPU clocks. */
    mfc0    $s7,$9
accu_lrp_issue_pc:
    sw      $a1,8($t9)
    sync
    mfc0    $a1,$9
    ori     $v0,$zero,LRP_OFFERED

    /* A register-only wait parks the CPU through most of the transfer.
       Both observer types use this same LW slot, spacing and Count brackets. */
.Lwait:
    mfc0    $t0,$9
    subu    $t0,$t0,$s7
    subu    $t0,$t0,$s6
    bltz    $t0,.Lwait
     nop
    mfc0    $t4,$9
accu_lrp_tap_pc:
    lw      $t5,0($s1)
    and     $t7,$t5,$s4
    mfc0    $t6,$9
    beq     $t7,$s5,.Lsave
     addiu  $v1,$zero,LRP_FOUND
    addu    $s6,$s6,$s2
    sltu    $t7,$s6,$s3
    beqz    $t7,.Lsave
     move   $v1,$zero
    move    $t1,$t4
    move    $t2,$t5
    ori     $v0,$v0,LRP_PREVIOUS
    b       .Lwait
     move   $t3,$t6

.Lsave:
    or      $v1,$v1,$v0
    sw      $s7,LRP_OFFER_LO($s0)
    sw      $a1,LRP_OFFER_HI($s0)
    sw      $t1,LRP_BEFORE_LO($s0)
    sw      $t2,LRP_BEFORE_VAL($s0)
    sw      $t3,LRP_BEFORE_HI($s0)
    sw      $t4,LRP_AFTER_LO($s0)
    sw      $t5,LRP_AFTER_VAL($s0)
    sw      $t6,LRP_AFTER_HI($s0)
    sw      $v1,LRP_DONE($s0)
.Lrestore:
    sw      $a2,LRP_EDGE_LO($s0)
    sw      $a3,LRP_EDGE_HI($s0)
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
accu_lrp_image_end:
    .set pop
