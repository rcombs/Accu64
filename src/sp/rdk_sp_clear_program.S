#include "rdk_sp_clear_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .section .rodata.rdk_sp_clear_image,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl rsc_image, rsc_image_end, rsc_first_offer, rsc_full_poll, rsc_busy_poll

    .macro pack_count target, lower, upper
    dsll32  \target,\lower,0
    dsll32  \upper,\upper,0
    dsrl32  \upper,\upper,0
    or      \target,\target,\upper
    .endm

    .macro spaced_poll
    beqz    $a1,2f
     move   $t6,$a1
1:  bnez    $t6,1b
     addiu  $t6,$t6,-1
2:
    .endm

    /* RDK boot/ipl3.c rsp_bzero_async: FULL, MEM_ADDR, DRAM_ADDR,
       WR_LEN. The bounded backedge and optional delay follow a busy
       FULL read. Both arms use the same store PC and issue brackets. */
    .macro offer slot, stamp
    lw      $t2,RSC_PLAN+\slot*RSC_SLOT_BYTES($s8)
    lw      $t3,RSC_PLAN+\slot*RSC_SLOT_BYTES+8($s8)
    lui     $v1,1
    .if \slot == 0
rsc_full_poll:
    .endif
3:  lw      $t0,20($t9)
    beqz    $t0,4f
     addiu  $v1,$v1,-1
    beqz    $v1,.Lfull_timeout
     nop
    spaced_poll
    b       3b
     nop
4:  sw      $a0,0($t9)
    sw      $t2,4($t9)
    mfc0    $t0,$9
    .if \slot == 0
rsc_first_offer:
    .endif
    sw      $t3,0($t8)
    mfc0    $t1,$9
    pack_count \stamp,$t0,$t1
    addiu   $a2,$a2,-1
    beqz    $a2,.Ldrain
     addiu  $v0,$v0,1
    .endm

rsc_image:
    addiu   $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $s8,64($sp)
    sd      $gp,72($sp)
    move    $s8,$a0
    move    $k0,$a3
    li      $t9,RSC_CODE
    addiu   $t1,$t9,rsc_image_end-rsc_image
1:  cache   0x14,0($t9)
    addiu   $t9,$t9,32
    bne     $t9,$t1,1b
     nop
    move    $t9,$s8
    addiu   $t1,$t9,112
2:  lw      $t0,0($t9)
    addiu   $t9,$t9,16
    bne     $t9,$t1,2b
     nop
    move    $s0,$zero
    move    $s1,$zero
    move    $s2,$zero
    move    $s3,$zero
    move    $s4,$zero
    move    $s5,$zero
    move    $s6,$zero
    move    $s7,$zero
    move    $gp,$zero

    sru_refresh_poll 4096
    addiu   $t8,$t7,RSC_BANK_AGE
    pack_count $k1,$v0,$t7
    beqz    $v1,.Ledge_timeout
     move   $v0,$zero
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t8
    bltz    $t0,1b
     nop

    lw      $a3,RSC_PHASE($s8)
    li      $t9,RSC_CODE
    addiu   $t9,$t9,.Lrunway-rsc_image+20
    accu_count_phase_jump $k0
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lopen
     nop
.Lopen:
    /* VR4300 User's Manual §6.3.3. Two samples three CPU clocks apart
       identify the half of the free-running Count tick at the gate. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    pack_count $gp,$t0,$t1
    lui     $t9,0xa404
    lw      $t8,RSC_REGISTER($s8)
    addiu   $a0,$zero,0x1000
    offer 0,$s0
    offer 1,$s1
    offer 2,$s2
    offer 3,$s3
    offer 4,$s4
    offer 5,$s5
    offer 6,$s6
    offer 7,$s7

.Ldrain:
    move    $t0,$zero
    move    $t1,$zero
    move    $t2,$zero
    lui     $v1,1
rsc_busy_poll:
.Lbusy_poll:
    mfc0    $t3,$9
    lw      $t4,24($t9)
    andi    $t6,$t4,1
    mfc0    $t5,$9
    beqz    $t6,.Lsave
     addiu  $a3,$zero,1
    move    $t0,$t3
    move    $t1,$t4
    move    $t2,$t5
    addiu   $v1,$v1,-1
    beqz    $v1,.Lsave
     move   $a3,$zero
    spaced_poll
    b       .Lbusy_poll
     nop

.Ledge_timeout:
.Lfull_timeout:
    move    $t0,$zero
    move    $t1,$zero
    move    $t2,$zero
    move    $t3,$zero
    move    $t4,$zero
    move    $t5,$zero
    move    $a3,$zero

.Lsave:
    sd      $k1,RSC_BANK($s8)
    sd      $gp,RSC_PHASE_STAMP($s8)
    sd      $s0,RSC_OFFER+0($s8)
    sd      $s1,RSC_OFFER+8($s8)
    sd      $s2,RSC_OFFER+16($s8)
    sd      $s3,RSC_OFFER+24($s8)
    sd      $s4,RSC_OFFER+32($s8)
    sd      $s5,RSC_OFFER+40($s8)
    sd      $s6,RSC_OFFER+48($s8)
    sd      $s7,RSC_OFFER+56($s8)
    sw      $t0,RSC_LAST_BUSY+0($s8)
    sw      $t1,RSC_LAST_BUSY+4($s8)
    sw      $t2,RSC_LAST_BUSY+8($s8)
    sw      $t3,RSC_FIRST_IDLE+0($s8)
    sw      $t4,RSC_FIRST_IDLE+4($s8)
    sw      $t5,RSC_FIRST_IDLE+8($s8)
    sw      $v0,RSC_COUNT($s8)
    sw      $a3,RSC_DONE($s8)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $s8,64($sp)
    ld      $gp,72($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32
rsc_image_end:
    .set pop
