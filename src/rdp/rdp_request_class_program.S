#include "rdp_request_class.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.rrc_image,"a",@progbits
    .balign 32
    .globl accu_rrc_image, accu_rrc_image_end, accu_rrc_open, accu_rrc_offer, accu_rrc_access, accu_rrc_tap
accu_rrc_image:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    lw      $s0,RRC_END($a0)
    lw      $s1,RRC_TARGET($a0)
    lw      $s2,RRC_DATA($a0)
    lw      $s3,RRC_AGE($a0)
    lw      $s4,RRC_ORIGIN($a0)
    lw      $a3,RRC_PHASE($a0)
    lw      $s5,RRC_PRIME($a0)
    lw      $s6,RRC_TAP($a0)
    lw      $s7,RRC_TAP_AGE($a0)
    lw      $k0,RRC_GATE($a0)
    lui     $a0,0xa410
    addiu   $t0,$a2,accu_rrc_image_end-accu_rrc_image
    addiu   $t9,$a2,.Lslide-accu_rrc_image+20
1:
    cache   0x14,0($a2)
    addiu   $a2,$a2,32
    bne     $a2,$t0,1b
     nop
    /* The uncached prime is the last RDRAM access before the opening.
       VR4300 User's Manual §6.3.3 defines Count at half PClock. */
    lw      $s5,0($s5)
    xori    $s5,$s5,RRC_CONSUME
    accu_count_phase_jump $s4
.Lslide:
    .rept 5
    nop
    .endr
    b       accu_rrc_open
     nop

    .balign 32
accu_rrc_open:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    mfc0    $t3,$9
accu_rrc_offer:
    sw      $s0,4($a0)
    sync
    mfc0    $t4,$9
    addu    $s3,$t4,$s3
2:
    mfc0    $v0,$9
    nop
    subu    $v0,$v0,$s3
    bltz    $v0,2b
     nop

    /* Explicit started-raster control. The accepted END is the whole
       triangle and no further END is written inside the window. */
    move    $s0,$zero
    move    $s4,$zero
    move    $k1,$zero
    beqz    $k0,6f
     move   $a2,$zero
    mfc0    $s0,$9
    lw      $k1,8($a0)
    lw      $a2,12($a0)
    mfc0    $s4,$9
6:
    move    $v1,$s2
    mfc0    $t5,$9
accu_rrc_access:
    lw      $v1,0($s1)             /* Patched to SW for SP RD_LEN or a tag store, or NOP. */
    xori    $v1,$v1,RRC_CONSUME
    sync
    mfc0    $t6,$9
    move    $t7,$zero
    move    $t8,$zero
    beqz    $s6,4f
     move   $t9,$zero
    addu    $s7,$t4,$s7
3:
    mfc0    $v0,$9
    nop
    subu    $v0,$v0,$s7
    bltz    $v0,3b
     nop
    mfc0    $t7,$9
accu_rrc_tap:
    lw      $t9,0($s6)             /* One local DMEM word or one DPC register. */
    mfc0    $t8,$9

    /* Keep the remaining raster interval free of stack, result and plan
       traffic. FullSync is admitted separately by the caller after this. */
4:
    addiu   $s3,$t4,RRC_CLOSE
5:
    mfc0    $v0,$9
    nop
    subu    $v0,$v0,$s3
    bltz    $v0,5b
     nop
    sw      $t0,RRC_OPEN($a1)
    sw      $t1,RRC_OPEN+4($a1)
    sw      $t2,RRC_OPEN+8($a1)
    sw      $t3,RRC_OFFER_LO($a1)
    sw      $t4,RRC_OFFER_HI($a1)
    sw      $t5,RRC_ACCESS_LO($a1)
    sw      $t6,RRC_ACCESS_HI($a1)
    sw      $v1,RRC_RESULT($a1)
    sw      $s5,RRC_PRIMED($a1)
    sw      $t7,RRC_TAP_LO($a1)
    sw      $t8,RRC_TAP_HI($a1)
    sw      $t9,RRC_TAP_VALUE($a1)
    sw      $s0,RRC_GATE_LO($a1)
    sw      $s4,RRC_GATE_HI($a1)
    sw      $k1,RRC_GATE_CURRENT($a1)
    sw      $a2,RRC_GATE_STATUS($a1)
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
accu_rrc_image_end:
    .set pop
