#include "sp_read_victims_refresh_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.160.victim_refresh,"a",@progbits
    .balign 32
    .globl accu_bvr_runner, accu_bvr_runner_end, accu_bvr_solo_release

    .macro bvr_record offset
    sw      $t2,\offset($s0)
    sw      $t4,\offset+4($s0)
    sw      $t5,\offset+8($s0)
    move    $t1,$t5
    move    $t2,$t3
    .endm

    .macro bvr_next stage
    bal     .Lbvr_edge
     nop
    beqz    $t6,.Lbvr_return
     ori    $v0,$zero,\stage
    .endm

accu_bvr_runner:
    /* a0: six-line demand, a1: original burst record, a2: CPU delay,
       a3: BANK and Cause trace. Warm code and stack before the edge. */
    daddiu  $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    move    $s7,$sp
    move    $s0,$a3
    li      $s1,0xa4700010
    lw      $s2,BVR_POLARITY($s0)
    xori    $s2,$s2,1
    sll     $s2,$s2,16
    lw      $s4,BVR_PARKED($s0)
    lw      $s5,BVR_OFFSET($s0)
    li      $t9,BVR_RUNNER
    addiu   $t0,$t9,accu_bvr_runner_end-accu_bvr_runner
1:  cache   0x14,0($t9)
    addiu   $t9,$t9,32
    bne     $t9,$t0,1b
     nop
    li      $t9,BVR_BURST
    addiu   $t0,$t9,BVR_BURST_BYTES
2:  cache   0x14,0($t9)
    addiu   $t9,$t9,32
    bne     $t9,$t0,2b
     nop
    li      $sp,BVR_STACK
    /* The legacy frame crosses three D-cache lines at this alignment. */
    sw      $zero,-32($sp)
    sw      $zero,-16($sp)
    sw      $zero,-8($sp)
    li      $t9,BVR_BURST
    sync
    mfc0    $t2,$9
    lw      $t1,0($s1)
    sw      $t1,BVR_INITIAL($s0)

    /* RFH1's two surrounding read brackets, with the target polarity
       one period after the final pre-edge. Retain the final pre-edge
       in saved registers through the original CPU burst. */
    bvr_next 1
    lui     $t7,1
    and     $t7,$t7,$t5
    beq     $t7,$s2,3f
     nop
    move    $t1,$t5
    move    $t2,$t3
    bvr_next 1
3:  bvr_record BVR_PRE
    bvr_next 2
    bvr_record BVR_PRE+12
    bvr_next 3
    addiu   $s6,$t4,BVR_PERIOD-BVR_LEAD
    beqz    $s4,13f
     nop
    addiu   $s6,$s6,BVR_LEAD-BVR_SOLO_LEAD
13:
    addu    $s6,$s6,$s5
    move    $s2,$t2
    move    $s3,$t4
    move    $s5,$t5
4:  mfc0    $t0,$9
    subu    $t0,$t0,$s6
    bltz    $t0,4b
     nop
    bnez    $s4,.Lbvr_solo
     nop

    /* This copy has the original six PC offsets and instruction
       sequence, including dependent XORs and Count brackets.
       VR4300 UM §§4.9, 11.3.2 and 12.5.2. */
    jalr    $t9
     nop
    lw      $t8,0($a1)
    b       .Lbvr_wait_irq
     move   $t7,$t8

.Lbvr_solo:
    lui     $t0,0xa404
    ori     $t1,$zero,0x12d
    mfc0    $t8,$9
accu_bvr_solo_release:
    sw      $t1,16($t0)
    sync
    mfc0    $t9,$9
    move    $t7,$t8

.Lbvr_wait_irq:
    /* No RDRAM traffic through the solo aperture. For the six loads,
       the first Cause tap follows the original +1024 quiet cut. */
5:  mfc0    $t0,$9
    mfc0    $t1,$13
    andi    $t1,$t1,0x400
    bnez    $t1,6f
     subu   $t2,$t0,$t8
    sltiu   $t2,$t2,4096
    bnez    $t2,5b
     move   $t7,$t0
    b       .Lbvr_return
     ori    $v0,$zero,4
6:  mfc0    $t4,$9
    beqz    $s4,8f
     nop
7:  mfc0    $t0,$9
    subu    $t1,$t0,$t9
    sltiu   $t1,$t1,1024
    bnez    $t1,7b
     nop
    sw      $t8,0($a1)
    sw      $t9,4($a1)
    sw      $t0,60($a1)
8:  mfc0    $t2,$9
    lw      $t1,0($s1)
    mfc0    $t3,$9
    sw      $t7,BVR_IRQ($s0)
    sw      $t4,BVR_IRQ+4($s0)
    sw      $s6,BVR_GATE($s0)
    sw      $s2,BVR_PRE+24($s0)
    sw      $s3,BVR_PRE+28($s0)
    sw      $s5,BVR_PRE+32($s0)
    sw      $t2,BVR_POST_READ($s0)
    sw      $t3,BVR_POST_READ+4($s0)
    sw      $t1,BVR_POST_READ+8($s0)
    xor     $t7,$s5,$t1
    sll     $t7,$t7,15
    bgez    $t7,9f
     nop
    move    $t4,$t3
    move    $t3,$t2
    move    $t5,$t1
    b       10f
     move   $t2,$s2
9:  bvr_next 5
10: bvr_record BVR_POST
    bvr_next 6
    bvr_record BVR_POST+12
    ori     $v0,$zero,7
.Lbvr_return:
    sw      $v0,BVR_STAGE($s0)
    move    $sp,$s7
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    jr      $ra
     daddiu $sp,$sp,80

.Lbvr_edge:
    ori     $t6,$zero,768
11: mfc0    $t3,$9
    lw      $t5,0($s1)
    mfc0    $t4,$9
    xor     $t7,$t1,$t5
    sll     $t7,$t7,15
    bltz    $t7,12f
     nop
    addiu   $t6,$t6,-1
    bnez    $t6,11b
     move   $t2,$t3
12: jr      $ra
     nop
    .balign 32
accu_bvr_runner_end:
    .set pop
