#include "sp_read_residue_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set noreorder
    .set noat
    .section .rodata.sp_read_residue,"a",@progbits
    .balign 32
    .globl sprr_image, sprr_body, sprr_close, sprr_ops
sprr_image:
    /* a0 is the plan, a1 the address of this warm image.
       The stack and plan are used before warming and after the close. */
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    lw      $s0,SPRR_ADDRESS($a0)
    lw      $s1,SPRR_ORIGIN($a0)
    lw      $s2,SPRR_PHASE($a0)
    lw      $s3,SPRR_SAMPLE($a0)
    lw      $s4,SPRR_EXPECT_FIRST($a0)
    lw      $s6,SPRR_EXPECT_SECOND($a0)
    ori     $s5,$zero,SPRR_XOR
    move    $t8,$a1
    addiu   $t1,$a1,SPRR_IMAGE_BYTES
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t1,1b
     nop
    sync

    sru_refresh_poll 1024
    move    $a0,$v0
    move    $a1,$t7
    beqz    $v1,.Lreturn
     lw     $a2,16($t9)
    addiu   $t2,$a1,SPRR_BANK_AGE
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,1b
     nop
    move    $v1,$zero
    move    $a3,$s2
    addiu   $t9,$t8,.Lpad-sprr_image+20
    accu_count_phase_jump $s1
.Lpad:
    .space 20,0
    b       .Lopen
     nop
.Lopen:
    /* VR4300 UM §6.3.3: Count advances every two clocks. The
       triplets recover both halves around the elapsed window. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
sprr_body:
    nop
    /* These seven slots hold the loads and their matched shams.
       An immediate load-use adds the interlock in VR4300 UM §4.6.5. */
    .space 28,0
sprr_close:
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    sw      $t0,0($s3)
    sw      $t1,4($s3)
    sw      $t2,8($s3)
    sw      $t3,12($s3)
    sw      $t4,16($s3)
    sw      $t5,20($s3)
    sw      $v0,SPRR_FIRST($s3)
    sw      $v1,SPRR_SECOND($s3)
    sw      $t7,SPRR_USE($s3)
    ori     $t0,$zero,1
    sw      $t0,SPRR_DONE($s3)
.Lreturn:
    sw      $a0,SPRR_EDGE($s3)
    sw      $a1,SPRR_EDGE+4($s3)
    sw      $a2,SPRR_RI($s3)
    lui     $t9,0xa470
    lw      $t0,16($t9)
    sw      $t0,SPRR_RI+4($s3)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .org sprr_image+SPRR_IMAGE_BYTES

sprr_ops:
    lw      $v0,0($s0)
    or      $v0,$s4,$zero
    xor     $t7,$v0,$s5
    xor     $t7,$s4,$s5
    andi    $t8,$v0,4
    andi    $t8,$s4,4
    subu    $t8,$s0,$t8
    lw      $v1,0($t8)
    or      $v1,$s6,$zero
    xor     $t7,$v1,$s5
