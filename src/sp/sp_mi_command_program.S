#include "sp_mi_command_layout.h"

    .set noreorder
    .set noat
    .section .rodata.accu64.sp_mi_command,"a",@progbits
    .balign 32
    .globl accu_mic_cpu, accu_mic_cpu_end
    .globl accu_mic_launch, accu_mic_command, accu_mic_drain, accu_mic_fill, accu_mic_latch
    .globl accu_mic_restore, accu_mic_fill_read, accu_mic_train
    .globl accu_mic_rsp, accu_mic_rsp_end, accu_mic_rsp_offer

/* VR4300 Programmer's Manual §§4.9 and 6.3.3. Count brackets the
 * instruction stream. An independent MI
 * MODE readback visit measures device response and the returned latch.
 * A register-only visit measures neither store delivery nor CPU readback. */
accu_mic_cpu:
    addiu   $sp,$sp,-96
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $fp,64($sp)
    lw      $s0,MIC_COMMAND_ADDR($a0)
    lw      $s1,MIC_COMMAND($a0)
    lw      $s2,MIC_FILL_ADDR($a0)
    lw      $s3,MIC_SINK_ADDR($a0)
    lw      $s4,MIC_MODE_ADDR($a0)
    lw      $s5,MIC_COMMAND_AGE($a0)
    lw      $s6,MIC_FILL_AGE($a0)
    lw      $s7,MIC_LAUNCH_ADDR($a0)
    lw      $fp,MIC_LAUNCH_VALUE($a0)
    lw      $a2,MIC_BANK($a0)
    lui     $a3,0xa470
    lui     $v1,1
    lui     $t4,0xa5a5
    ori     $t4,$t4,0xa5a5
    dsll32  $t5,$t4,0
    dsll32  $t4,$t4,0
    dsrl32  $t4,$t4,0
    or      $t4,$t4,$t5

    /* Every line up to the post-window sink is warmed before the RI edge.
       From launch until that sink only the selected command and optional
       consuming store can generate a CPU data access. */
    addiu   $t9,$a1,accu_mic_cpu_end-accu_mic_cpu
    move    $t8,$a1
1:
    cache   0x14,0($t8)
    addiu   $t8,$t8,32
    sltu    $t0,$t8,$t9
    bnez    $t0,1b
     nop
    ori     $t0,$zero,0x10f
    sw      $t0,0($s4)
    sd      $t4,256($s3)
    sync
    mfc0    $t1,$9
2:
    mfc0    $t0,$9
    lw      $a1,16($a3)
    mfc0    $t2,$9
    and     $t3,$a1,$v1
    bne     $t3,$a2,3f
     subu   $t3,$t2,$t1
    sltiu   $t3,$t3,MIC_EDGE_TIMEOUT
    bnez    $t3,2b
     nop
    b       9f
     nop
3:
    move    $t1,$t2
4:
    mfc0    $t0,$9
    lw      $a1,16($a3)
    mfc0    $t2,$9
    and     $t3,$a1,$v1
    beq     $t3,$a2,5f
     subu   $t3,$t2,$t1
    sltiu   $t3,$t3,MIC_EDGE_TIMEOUT
    bnez    $t3,4b
     nop
    b       9f
     nop
5:
    sw      $t0,MIC_EDGE_LO($a0)
    sw      $t2,MIC_EDGE_HI($a0)
    sw      $a1,MIC_RI_EDGE($a0)
    addiu   $t2,$t2,MIC_SETTLE
6:
    mfc0    $t0,$9
    subu    $t3,$t0,$t2
    bltz    $t3,6b
     nop

    /* Sample both before and through each programmed gate. The loop
       carries the last negative and first positive Cause brackets. */
    move    $v0,$zero
    move    $v1,$zero
    move    $a3,$zero
    move    $t6,$zero
    mfc0    $t0,$9
accu_mic_launch:
    sw      $fp,0($s7)
    mfc0    $t1,$9
    addu    $s5,$s5,$t1
    addu    $s6,$s6,$t1
    addiu   $s7,$t1,MIC_WINDOW
    move    $t2,$s5

    .macro mic_gate
.Lgate\@:
    mfc0    $t8,$9
    mfc0    $a2,$13
    mfc0    $t9,$9
    andi    $fp,$a2,0x400
    bnez    $a3,.Lafter\@
     nop
    beqz    $fp,.Lnegative\@
     nop
    move    $v1,$t9
    b       .Lafter\@
     move   $a3,$a2
.Lnegative\@:
    move    $v0,$t8
.Lafter\@:
    subu    $t8,$t9,$t2
    bltz    $t8,.Lgate\@
     nop
    .endm

    mic_gate
    mfc0    $a1,$9
accu_mic_command:
    sw      $s1,0($s0)
    mfc0    $t3,$9
accu_mic_drain:
    nop
    or      $t7,$t6,$zero
    mfc0    $s5,$9
.Lafter_command:

    move    $t2,$s6
    mic_gate
    mfc0    $s6,$9
accu_mic_fill:
    nop
    mfc0    $s1,$9
    move    $t5,$zero
accu_mic_fill_read:
    nop
    or      $s2,$t5,$zero
    mfc0    $t5,$9
    move    $t2,$s7
    mic_gate
    mfc0    $s7,$9
    move    $t2,$zero
accu_mic_latch:
    nop
    sd      $t4,0($s3)
    sync
    lw      $t8,0($s4)
    andi    $t9,$t8,0x80
    beqz    $t9,8f
     ori    $t9,$t8,0x80
    andi    $t9,$t9,0xff
7:
    sw      $t9,0($s4)
    sync
    lw      $t8,0($s4)
    andi    $t8,$t8,0x80
    bnez    $t8,7b
     nop
8:
    sw      $t0,MIC_RELEASE_LO($a0)
    sw      $t1,MIC_RELEASE_HI($a0)
    sw      $a1,MIC_ISSUE_LO($a0)
    sw      $t3,MIC_ISSUE_HI($a0)
    sw      $s5,MIC_DRAIN($a0)
    sw      $s6,MIC_FILL_LO($a0)
    sw      $s1,MIC_FILL_HI($a0)
    sw      $v0,MIC_PENDING_LO($a0)
    sw      $v1,MIC_PENDING_HI($a0)
    sw      $s7,MIC_ENDPOINT($a0)
    sw      $t2,MIC_LATCH($a0)
    sw      $a3,MIC_CAUSE($a0)
    sw      $t7,MIC_ORDERED($a0)
    sw      $t5,MIC_FILL_RETURN($a0)
    sw      $s2,MIC_FILL_WORD($a0)
9:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $fp,64($sp)
    jr      $ra
     addiu  $sp,$sp,96
/* Optional command-only train. Each extra offer has the same static
   four-instruction cadence, through the same address as the first. */
    .balign 32
accu_mic_train:
    .rept MIC_TRAIN_STORES
    sw      $s1,0($s0)
    nop
    nop
    nop
    .endr
    b       .Lafter_command
     mfc0   $s5,$9

    .balign 32
accu_mic_restore:
    lui     $t0,0xa430
    lui     $t2,0xa5a5
    ori     $t2,$t2,0xa5a5
    dsll32  $t3,$t2,0
    dsrl32  $t2,$t3,0
    or      $t2,$t2,$t3
    ori     $a0,$a0,0x100
    cache   0x14,32($a2)
    sw      $a0,0($t0)
    sd      $t2,0($a1)
    sync
    jr      $ra
     nop
    .balign 32
accu_mic_cpu_end:

/* Fixed IMEM worker. In the dry visit the offer is a NOP. The local
 * SP_BUSY loop supplies BREAK/IP2 for both variants, without CPU MMIO. */
    .balign 32
accu_mic_rsp:
    addiu   $8,$0,64
1:
    bnez    $8,1b
     addiu  $8,$8,-1
    addiu   $9,$0,319
accu_mic_rsp_offer:
    mtc0    $9,$2
2:
    mfc0    $10,$6
    bnez    $10,2b
     nop
    break
    .balign 8
accu_mic_rsp_end:
