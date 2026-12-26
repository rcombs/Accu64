#include "return_branch_layout.h"

    .section .rodata.resident_bridge,"a",@progbits
    .balign 32
    .set push
    .set noreorder
    .set noat
    .globl rbb_image,rbb_load,rbb_return,rbb_wrong,rbb_ops,rbb_taps
rbb_image:
    move    $t0,$sp
    addiu   $sp,$a0,RBI_STACK_TOP-80
    sd      $t0,0($sp)
    sd      $ra,8($sp)
    sd      $s0,16($sp)
    sd      $s1,24($sp)
    sd      $s2,32($sp)
    sd      $s3,40($sp)
    sd      $s4,48($sp)
    sd      $s5,56($sp)
    sd      $s6,64($sp)
    sd      $s7,72($sp)
    move    $s0,$a0
    move    $t1,$a1
    addiu   $t0,$a1,RBB_CODE_BYTES
1:  cache   0x14,0($t1)
    addiu   $t1,$t1,32
    bne     $t1,$t0,1b
     nop
    lw      $s1,RBB_PORT($s0)
    lw      $s2,RBB_ORIGIN($s0)
    lw      $s3,RBB_COMPARE($s0)
    lw      $s4,RBB_EXPECT($s0)
    lw      $s6,RBB_STALE($s0)
    addiu   $s7,$a1,RBB_LOAD_OFF
    addiu   $t9,$a1,.Lrbb_gate_end-rbb_image

    .macro rbb_tags offset
    cache   0x04,0($s7)
    nop
    nop
    mfc0    $t6,$28
    cache   0x04,32($s7)
    nop
    nop
    mfc0    $t7,$28
    sw      $t6,\offset($s0)
    sw      $t7,\offset+4($s0)
    .endm

    rbb_tags RBB_TAGS
    sync
    /* Prime the RDRAM row after the I-cache and frame are ready.
       No data reference intervenes before the timed uncached LW. */
    lw      $s5,0($a2)
    or      $s5,$s5,$zero
    move    $v0,$zero
    mfc0    $v1,$9              /* A wrong landing skips the real first close. */
    accu_count_phase_jump $s2
    .rept 5
    nop
    .endr
.Lrbb_gate_end:
    b       .Lrbb_open
     nop

    .org rbb_image+RBB_LOAD_OFF-36
.Lrbb_open:
    /* ROS1's launch geometry. Count advances every two CPU cycles
       (VR4300 UM §6.3.3). The final two taps have equal Count halves. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
rbb_load:
    /* Install an actual BEQ/BNE and a NOP delay slot, or an SRL
       control. Both possible branch target lines are resident. */
    .space 4*RBB_BODY_WORDS
rbb_wrong:
    b       .Lrbb_record
     move   $a3,$zero
rbb_return:
    ori     $a3,$zero,1
.Lrbb_record:
    sync
    rbb_tags RBB_TAGS+8
    sw      $t0,RBB_OPEN($s0)
    sw      $t1,RBB_OPEN+4($s0)
    sw      $t2,RBB_OPEN+8($s0)
    sw      $v1,RBB_CLOSE($s0)
    sw      $t4,RBB_CLOSE+4($s0)
    sw      $t5,RBB_CLOSE+8($s0)
    sw      $s6,RBB_VALUE($s0)
    sw      $v0,RBB_CONSUMED($s0)
    sw      $s5,RBB_PRIME($s0)
    sw      $a3,RBB_PATH($s0)
    ld      $t0,0($sp)
    ld      $ra,8($sp)
    ld      $s0,16($sp)
    ld      $s1,24($sp)
    ld      $s2,32($sp)
    ld      $s3,40($sp)
    ld      $s4,48($sp)
    ld      $s5,56($sp)
    ld      $s6,64($sp)
    ld      $s7,72($sp)
    jr      $ra
     move   $sp,$t0

    .org rbb_image+RBB_CODE_BYTES
rbb_ops:
    lw      $s6,0($s1)
    lw      $zero,0($s1)
    srl     $v0,$s6,16
    srl     $v0,$s4,16
    sync
rbb_taps:
    mfc0    $v1,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    .set pop
