#include "rsp_imem_mixed_brackets_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .section .rodata.rsp_imem_mixed_brackets,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl mbb_sampler
mbb_sampler:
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
    lw      $s1,MBB_ADDRESS($a1)
    lw      $s2,MBB_THRESHOLD($a1)
    lw      $s3,MBB_END($a1)
    lw      $s4,MBB_DELAY($a1)
    lw      $s5,MBB_PHASE($a1)
    lw      $s6,MBB_ORIGIN($a1)
    move    $s7,$a2
    .irp offset,0,16,32,48,64,80,96,112
    lw      $t0,\offset($s0)
    .endr

    /* Finish setup and warm the entire image before sampling RI.
       BANK reads finish before the RSP can offer either descriptor. */
    addiu   $t0,$a2,MBB_CODE_BYTES
1:  cache   0x14,0($a2)
    addiu   $a2,$a2,32
    bne     $a2,$t0,1b
     nop
    sru_refresh_poll 4096
    sw      $v0,MBB_BANK_EDGE($s0)
    sw      $t7,MBB_BANK_EDGE+4($s0)
    beqz    $v1,.Lreturn
     addiu  $t8,$t7,MBB_RELEASE_AGE
    lw      $t0,16($t9)
    sw      $t0,MBB_RI_WORD($s0)

    lui     $a1,0xa404
    ori     $t1,$zero,1
    li      $t6,MBB_WAIT_START
    li      $t7,MBB_WAIT_LIMIT
.Lrelease_wait:
    mfc0    $t0,$9
    subu    $t0,$t0,$t8
    bltz    $t0,.Lrelease_wait
     nop
    mfc0    $v1,$9
    sw      $t1,16($a1)
    sync
    mfc0    $t2,$9
    sw      $v1,MBB_RELEASE($s0)
    sw      $t2,MBB_RELEASE+4($s0)
    addu    $t6,$t2,$t6
    addu    $t7,$t2,$t7

.Lquiet:
    mfc0    $t0,$9
    subu    $t0,$t0,$t6
    bltz    $t0,.Lquiet
     nop
    move    $v0,$zero
    move    $t8,$zero
.Lcursor:
    mfc0    $t0,$9
    lw      $t1,4($a1)
    mfc0    $t2,$9
    sltu    $t3,$t1,$s2
    beqz    $t3,.Lthreshold
     sltu   $t4,$t1,$s3
    move    $v0,$t0
    move    $t8,$t1
    subu    $t3,$t2,$t7
    bltz    $t3,.Lcursor
     nop
    b       .Lmissed
     nop
.Lthreshold:
    beqz    $t4,.Lmissed
     xori   $a2,$s4,MBB_EARLY_SHIFT
    /* The shortest wait is already within setup overhead. Produce
       the small stagger as exact warm instruction slots instead. */
    sltu    $a3,$zero,$a2
    subu    $a3,$zero,$a3
    and     $s4,$s4,$a3
    addu    $s4,$s4,$t2
    move    $s2,$v0
    move    $s3,$t2
    move    $t2,$s6
    move    $s6,$t8
.Larm:
    mfc0    $t0,$9
    subu    $t0,$t0,$s4
    bltz    $t0,.Larm
     nop
    move    $a3,$s5
    addiu   $t9,$s7,.Lpad-mbb_sampler+20
    move    $s7,$t1
    accu_count_phase_jump $t2
.Lpad:
    .space 20,0
    bnez    $a2,.Lsample
     nop
    .rept 2*MBB_EARLY_SHIFT
    nop
    .endr

    /* Count advances at half PClock (VR4300 UM §6.3.3).
       Every read is enclosed by adjacent stamps. All eight words
       and stamps remain in registers until the final read closes. */
.Lsample:
    mfc0    $s4,$9
    nop
    nop
    mfc0    $s5,$9
    nop
    nop
    nop
    nop
    mfc0    $t0,$9
    lw      $v0,0($s1)
    mfc0    $t1,$9
    lw      $v1,0($s1)
    mfc0    $t2,$9
    lw      $a0,0($s1)
    mfc0    $t3,$9
    lw      $a1,0($s1)
    mfc0    $t4,$9
    lw      $a2,0($s1)
    mfc0    $t5,$9
    lw      $a3,0($s1)
    mfc0    $t6,$9
    lw      $k0,0($s1)
    mfc0    $t7,$9
    lw      $k1,0($s1)
    mfc0    $t8,$9

    sw      $s2,MBB_ANCHOR($s0)
    sw      $s3,MBB_ANCHOR+4($s0)
    sw      $s7,MBB_CURSOR($s0)
    sw      $s6,MBB_PREV_CURSOR($s0)
    sw      $s4,MBB_OPENING($s0)
    sw      $s5,MBB_OPENING+4($s0)
    sw      $t0,MBB_OPENING+8($s0)
    sw      $v0,MBB_VALUES($s0)
    sw      $v1,MBB_VALUES+4($s0)
    sw      $a0,MBB_VALUES+8($s0)
    sw      $a1,MBB_VALUES+12($s0)
    sw      $a2,MBB_VALUES+16($s0)
    sw      $a3,MBB_VALUES+20($s0)
    sw      $k0,MBB_VALUES+24($s0)
    sw      $k1,MBB_VALUES+28($s0)
    sw      $t1,MBB_ENDS($s0)
    sw      $t2,MBB_ENDS+4($s0)
    sw      $t3,MBB_ENDS+8($s0)
    sw      $t4,MBB_ENDS+12($s0)
    sw      $t5,MBB_ENDS+16($s0)
    sw      $t6,MBB_ENDS+20($s0)
    sw      $t7,MBB_ENDS+24($s0)
    sw      $t8,MBB_ENDS+28($s0)
    ori     $t0,$zero,1
    b       .Lreturn
     sw     $t0,MBB_COMPLETE($s0)
.Lmissed:
    sw      $v0,MBB_ANCHOR($s0)
    sw      $t2,MBB_ANCHOR+4($s0)
    sw      $t1,MBB_CURSOR($s0)
    sw      $t8,MBB_PREV_CURSOR($s0)
.Lreturn:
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
    .org mbb_sampler+MBB_CODE_BYTES
    .set pop
