#include "sp_register_cadence_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.sp_register_cadence,"a",@progbits
    .balign 32
    .globl wrh_image, wrh_release, wrh_load
wrh_image:
    /* a0 capture, a1 register, a2 DPC reference, a3 phase and launch command. */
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
    move    $s0,$a0
    move    $s1,$a1
    move    $s2,$a2
    bal     1f
     move   $s7,$a3
1:  addiu   $t0,$ra,wrh_image-1b
    addiu   $t1,$t0,WRH_IMAGE_BYTES
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync

    /* All later work through the last Count stamp uses registers and
       device reads. The SP command PC is common to both treatments. */
    lui     $a0,0xa440
    mfc0    $t1,$9
    lui     $t2,0x20
    addu    $t1,$t1,$t2
    ori     $t3,$zero,190
3:  mfc0    $s5,$9
    lw      $t4,16($a0)
    mfc0    $t0,$9
    andi    $t4,$t4,0x3fe
    subu    $t0,$t0,$t1
    bgez    $t0,.Ltimeout
     nop
    bne     $t4,$t3,3b
     nop
4:  mfc0    $t5,$9
    lw      $t4,16($a0)
    mfc0    $s6,$9
    andi    $t4,$t4,0x3fe
    subu    $t0,$s6,$t1
    bgez    $t0,.Ltimeout
     nop
    bne     $t4,$t3,6f
     nop
    b       4b
     move   $s5,$t5
6:
    addiu   $t0,$t4,-192
    bnez    $t0,.Ltimeout
     lui    $t0,0xa404
    srl     $t1,$s7,8
    bal     7f
     ori    $a3,$zero,5
7:  addiu   $t9,$ra,.Lrelease_phase-7b
    accu_count_phase_jump $s2
    .rept 5
    nop
    .endr
.Lrelease_phase:
    b       .Lrelease_stamp
     nop
.Lrelease_stamp:
    /* The triplet gate labels its third stamp. Eight clocks earlier
       here is phase 3, so the release stamp three clocks later is 0. */
    mfc0    $k1,$9
    nop
    nop
    mfc0    $s3,$9
wrh_release:
    sw      $t1,16($t0)      /* CLEAR_HALT or a zero command on the parked RSP. */
    sync
    mfc0    $s4,$9
    andi    $a3,$s7,0xff

    .macro wrh_gate
1:  mfc0    $t0,$9
    nop
    subu    $t0,$t0,$t8
    bltz    $t0,1b
     nop
    .endm
    addiu   $t8,$s3,WRH_PRE_AGE-128
    wrh_gate
    lw      $k0,16($a0)
    bal     5f
     addiu  $t8,$s3,WRH_PRE_AGE-32
5:  addiu   $t9,$ra,.Lopen-5b
    wrh_gate
    addiu   $t8,$t8,32
    /* Use the measured Count half to reach the exact target. The first
       instruction at the jump target issues 18 clocks after the second
       stamp. The remaining clocks come from the entered NOPs. */
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    subu    $t6,$t7,$t6
    ori     $t0,$zero,2
    subu    $t6,$t0,$t6
    subu    $t7,$t8,$t7
    sll     $t7,$t7,1
    addu    $t7,$t7,$a3
    subu    $t7,$t7,$t6
    addiu   $t7,$t7,-18
    sltiu   $t0,$t7,64
    beqz    $t0,.Ltimeout
     nop
    sll     $t7,$t7,2
    subu    $t9,$t9,$t7
    jr      $t9
     nop
    .rept 64
    nop
    .endr

    /* The Count stamps mark dependent use of the completed load.
       VR4300 UM §§4.7.9 and 6.3.3 describe load bypassing and Count. */
    .macro wrh_read reg
    lw      \reg,0($s1)
    or      \reg,\reg,$zero
    .endm
.Lopen:
    mfc0    $fp,$9
    nop
    nop
    mfc0    $s7,$9
wrh_load:
    wrh_read $t0
    mfc0    $a0,$9
    wrh_read $t1
    wrh_read $t2
    wrh_read $t3
    mfc0    $a1,$9
    wrh_read $t4
    wrh_read $t5
    wrh_read $t6
    wrh_read $t7
    mfc0    $a2,$9
    wrh_read $t8
    wrh_read $t9
    wrh_read $v0
    wrh_read $v1
    mfc0    $a3,$9
    lui     $s2,0xa440
    lw      $s2,16($s2)
    sw      $s3,WRH_RELEASE($s0)
    sw      $s4,WRH_RELEASE+4($s0)
    sw      $s5,WRH_EDGE($s0)
    sw      $s6,WRH_EDGE+4($s0)
    sw      $k0,WRH_BEAM($s0)
    sw      $fp,WRH_PRE_OPEN($s0)
    sw      $s7,WRH_OPEN($s0)
    sw      $a0,WRH_CLOSE($s0)
    sw      $a1,WRH_CLOSE+4($s0)
    sw      $a2,WRH_CLOSE+8($s0)
    sw      $a3,WRH_CLOSE+12($s0)
    sw      $t0,WRH_DATA($s0)
    sw      $t1,WRH_DATA+4($s0)
    sw      $t2,WRH_DATA+8($s0)
    sw      $t3,WRH_DATA+12($s0)
    sw      $t4,WRH_DATA+16($s0)
    sw      $t5,WRH_DATA+20($s0)
    sw      $t6,WRH_DATA+24($s0)
    sw      $t7,WRH_DATA+28($s0)
    sw      $t8,WRH_DATA+32($s0)
    sw      $t9,WRH_DATA+36($s0)
    sw      $v0,WRH_DATA+40($s0)
    sw      $v1,WRH_DATA+44($s0)
    sw      $s2,WRH_CLOSE_BEAM($s0)
    sw      $k1,WRH_PRE_RELEASE($s0)
    b       .Lreturn
     ori    $v0,$zero,1
.Ltimeout:
    move    $v0,$zero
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
    .org wrh_image + WRH_IMAGE_BYTES
    .set pop
