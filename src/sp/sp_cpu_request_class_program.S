#include "sp/sp_cpu_request_class_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.sp_cpu_request_class_image,"a",@progbits
    .balign 32
    .globl crc_image, crc_end, crc_operation, crc_release, crc_close, crc_prep_read, crc_no_backing
    .globl crc_finish, crc_capture_backing, crc_capture_backing_end

    .macro stamp first,middle,last
    mfc0    \first,$9
    nop
    nop
    mfc0    \middle,$9
    .rept 4
    nop
    .endr
    mfc0    \last,$9
    .endm

    .macro save_stamp offset,first,middle,last
    sw      \first,\offset($a0)
    sw      \middle,\offset+4($a0)
    sw      \last,\offset+8($a0)
    .endm

    .macro tags offset,index
    cache   0x04,0(\index)
    nop
    nop
    mfc0    $t1,$28
    nop
    cache   0x05,0(\index)
    nop
    nop
    mfc0    $t2,$28
    nop
    sw      $t1,\offset($a0)
    sw      $t2,\offset+4($a0)
    .endm

crc_image:
    sd      $s0,CRC_SAVE($a0)
    sd      $s1,CRC_SAVE+8($a0)
    sd      $s2,CRC_SAVE+16($a0)
    sd      $s3,CRC_SAVE+24($a0)
    sd      $s4,CRC_SAVE+32($a0)
    sd      $s5,CRC_SAVE+40($a0)
    sd      $s6,CRC_SAVE+48($a0)
    sd      $s7,CRC_SAVE+56($a0)
    li      $t0,CRC_CODE
    addiu   $t1,$t0,crc_end-crc_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    lw      $s7,CRC_TARGET($a0)
    lw      $t8,CRC_SEED($a0)
    lw      $t0,CRC_PREP($a0)
    li      $a2,CRC_NEW_WORD
    andi    $t1,$t0,CRC_PREP_D
    beqz    $t1,2f
     cache  0x00,0($s7)
    lw      $t1,0($t8)
    andi    $t1,$t0,CRC_PREP_DIRTY
    beqz    $t1,2f
     nop
    sw      $a2,0($t8)
    li      $t1,CRC_NEW_TAIL
    sw      $t1,12($t8)
    lui     $t1,0x2000
    or      $t1,$t8,$t1
crc_prep_read:
    lw      $t2,0($t1)
    sw      $t2,CRC_PREP_BACKING($a0)
2:  andi    $t1,$t0,CRC_PREP_I_HOT
    bnezl   $t1,7f
     cache  0x14,0($s7)
7:  tags CRC_TAG_BEFORE,$s7

    /* The VR4300 CACHE operations above select the candidate tag before
       the RI edge and clean row primers. Everything between the primers
       and the recorded return is in registers and warmed instructions. */
    lw      $at,CRC_ORIGIN($a0)
    lw      $a3,CRC_PHASE($a0)
    lw      $k0,CRC_DELAY($a0)
    li      $t0,CRC_CODE
    addiu   $t0,$t0,.Lpad_end-crc_image
    sll     $k0,$k0,2
    subu    $k0,$t0,$k0
    sync
    sru_refresh_poll
    beqz    $v1,.Lbad
     sw     $v0,CRC_EDGE($a0)
    sw      $t7,CRC_EDGE+4($a0)
    lw      $t0,16($t9)
    sw      $t0,CRC_RI($a0)
    lw      $t4,CRC_PRIME($a0)
    lw      $t5,CRC_PRIME+4($a0)
    lw      $t8,CRC_PRIME+8($a0)
    lw      $t9,CRC_PRIME+12($a0)
    addiu   $s0,$t7,512
    addiu   $t7,$s0,-256
1:  mfc0    $t0,$9
    subu    $t1,$t0,$t7
    bltz    $t1,1b
     nop
    lw      $t1,0($t4)
    lw      $t1,0($t5)
    addiu   $t7,$s0,-96
2:  mfc0    $t0,$9
    subu    $t1,$t0,$t7
    bltz    $t1,2b
     nop
    lw      $t1,0($t8)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    save_stamp CRC_PRIMED,$t0,$t2,$t1
    addiu   $t7,$s0,-52
3:  mfc0    $t0,$9
    subu    $t1,$t0,$t7
    bltz    $t1,3b
     nop
    lw      $t1,0($t9)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    save_stamp CRC_PRIMED+12,$t0,$t2,$t1
    lw      $s7,CRC_ADDRESS($a0)
    li      $a1,CRC_CODE
    addiu   $a1,$a1,crc_close-crc_image
    lui     $v1,0xa404
    ori     $v0,$zero,1
    move    $k1,$zero
4:  mfc0    $t0,$9
    subu    $t1,$t0,$s0
    bltz    $t1,4b
     nop

    li      $t9,CRC_CODE
    addiu   $t9,$t9,.Lrelease_gate-crc_image
    accu_count_phase_jump $at
    .rept 5
    nop
    .endr
.Lrelease_gate:
    b       .Lrelease_stamp
     nop
.Lrelease_stamp:
    stamp   $s3,$s4,$s5
    nop
crc_release:
    sw      $v0,16($v1)
    sync
    mfc0    $s6,$9
    jr      $k0
     move   $v1,$zero
    .rept CRC_PAD
    nop
    .endr
.Lpad_end:
    stamp   $t0,$t1,$t2
    nop
crc_operation:
    nop                         /* One LW, SW, CACHE, JR or dry instruction. */
     nop
crc_close:
    or      $v1,$v1,$zero
    stamp   $t3,$t4,$t5

    /* VR4300 ch. 16 defines SYNC as a compatibility NOP. Stamp it
       separately from the same-address read that can drain the write. */
    move    $s0,$zero
    move    $s1,$zero
    move    $s2,$zero
    move    $t7,$zero
    move    $t8,$zero
    lw      $a2,CRC_FENCE_ADDRESS($a0)
    beqz    $a2,5f
     nop
    mfc0    $s0,$9
    sync
    mfc0    $s1,$9
    lw      $k1,0($a2)
    or      $k1,$k1,$zero
    mfc0    $s2,$9
    lw      $t7,12($a2)
    or      $t7,$t7,$zero
    mfc0    $t8,$9
5:  mfc0    $a1,$9
6:  mfc0    $a2,$13
    nop
    mfc0    $a3,$9
    andi    $a2,$a2,0x400
    bnez    $a2,8f
     subu   $t9,$a3,$s5
    sltiu   $t9,$t9,1000
    bnez    $t9,6b
     move   $a1,$a3
    b       .Lbad
     nop
8:  save_stamp CRC_RELEASE,$s3,$s4,$s5
    sw      $s6,CRC_RELEASED($a0)
    save_stamp CRC_OPEN,$t0,$t1,$t2
    save_stamp CRC_CLOSE,$t3,$t4,$t5
    sw      $v1,CRC_VALUE($a0)
    sw      $k1,CRC_FENCE_WORD($a0)
    sw      $t7,CRC_TAIL_WORD($a0)
    sw      $t8,CRC_TAIL_CLOSE($a0)
    save_stamp CRC_FENCE,$s0,$s1,$s2
    addiu   $a1,$a1,-2
    sw      $a1,CRC_IRQ($a0)
    sw      $a3,CRC_IRQ+4($a0)
    lw      $t0,CRC_TARGET($a0)
    tags CRC_TAG_AFTER,$t0
    mtc0    $zero,$28
crc_finish:
    b       .Lreturn
     move   $v0,$zero
.Lbad:
    ori     $v0,$zero,1
.Lreturn:
    ld      $s0,CRC_SAVE($a0)
    ld      $s1,CRC_SAVE+8($a0)
    ld      $s2,CRC_SAVE+16($a0)
    ld      $s3,CRC_SAVE+24($a0)
    ld      $s4,CRC_SAVE+32($a0)
    ld      $s5,CRC_SAVE+40($a0)
    ld      $s6,CRC_SAVE+48($a0)
    ld      $s7,CRC_SAVE+56($a0)
    jr      $ra
     nop
    .balign 32
crc_end:
crc_no_backing:
    or      $t2,$zero,$zero

    /* Only DVP1 installs this continuation. The SP interrupt and tag
       observation have closed the aperture. Sample the uncached
       backing before any caller storage can displace the private line. */
crc_capture_backing:
    lw      $t0,CRC_SEED($a0)
    lui     $t1,0x2000
    or      $t0,$t0,$t1
    .irp offset,0,4,8,12
    lw      $t1,\offset($t0)
    sw      $t1,CRC_VICTIM_BACKING+\offset($a0)
    .endr
    b       .Lreturn
     nop
crc_capture_backing_end:
    .set pop
