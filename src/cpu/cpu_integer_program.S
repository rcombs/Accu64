    .set noreorder
    .set noat

    .macro start name
    .section .text.accu_integer_\name,"ax",@progbits
    .globl accu_integer_\name
    .ent accu_integer_\name
accu_integer_\name:
    .endm

    .macro finish name
    .end accu_integer_\name
    .endm

    /* Wide cases take the output address in a0 and the operand table in a1. */
    start ld_sd
    ld     $t0,0($a1)
    jr     $ra
     sd    $t0,0($a0)
    finish ld_sd

    start daddiu
    ld     $t0,0($a1)
    daddiu $t1,$t0,1
    daddiu $t2,$t1,-1
    sd     $t1,0($a0)
    jr     $ra
     sd    $t2,8($a0)
    finish daddiu

    start daddu
    ld     $t0,0($a1)
    ori    $t1,$zero,1
    daddu  $t2,$t0,$t1
    jr     $ra
     sd    $t2,0($a0)
    finish daddu

    start dsubu
    ld     $t0,8($a1)
    ori    $t1,$zero,1
    dsubu  $t2,$t0,$t1
    jr     $ra
     sd    $t2,0($a0)
    finish dsubu

    start shifts
    ld     $t0,32($a1)
    ld     $t1,16($a1)
    dsll32 $t2,$t0,0
    dsrl32 $t3,$t0,0
    dsra32 $t4,$t1,0
    sd     $t2,0($a0)
    sd     $t3,8($a0)
    jr     $ra
     sd    $t4,16($a0)
    finish shifts

    start compare
    ld     $t0,16($a0)
    ld     $t1,24($a0)
    slt    $v0,$t0,$t1
    sltu   $t2,$t0,$t1
    sll    $t2,$t2,1
    or     $v0,$v0,$t2
    slt    $t2,$t1,$t0
    sll    $t2,$t2,2
    or     $v0,$v0,$t2
    sltu   $t2,$t1,$t0
    sll    $t2,$t2,3
    or     $v0,$v0,$t2
    ld     $t0,0($a0)
    ld     $t1,8($a0)
    slt    $t2,$t0,$t1
    sll    $t2,$t2,4
    or     $v0,$v0,$t2
    sltu   $t2,$t0,$t1
    sll    $t2,$t2,5
    jr     $ra
     or    $v0,$v0,$t2
    finish compare

    .macro mul name, lhs, rhs
    start \name
    ld     $t0,\lhs($a1)
    ld     $t1,\rhs($a1)
    \name  $t0,$t1
    mfhi   $t2
    mflo   $t3
    sd     $t2,0($a0)
    jr     $ra
     sd    $t3,8($a0)
    finish \name
    .endm

    mul dmultu,32,40
    mul dmult,48,56

    .macro divide name, lhs
    start \name
    ld     $t0,\lhs($a1)
    ori    $t1,$zero,10
    /* The explicit zero destination suppresses GAS's divide-check macro. */
    \name  $zero,$t0,$t1
    mflo   $t2
    mfhi   $t3
    sd     $t2,0($a0)
    jr     $ra
     sd    $t3,8($a0)
    finish \name
    .endm

    divide ddivu,64
    divide ddiv,72

    /* The two byte walks differ only in the width of pointer arithmetic.
     * The cursor advances in the branch slot, including on the NUL byte. */
    .macro byte_walk name, increment, subtract
    start \name
    \increment $v0,$a0,1
1:
    lbu    $v1,0($a0)
    bnez   $v1,1b
     \increment $a0,$a0,1
    jr     $ra
     \subtract  $v0,$a0,$v0
    finish \name
    .endm

    byte_walk strlen32,addiu,subu
    byte_walk strlen64,daddiu,dsubu

    /* Both tail paths reach a leaf that returns directly to the C caller.
     * Each jump slot and the leaf's return slot contribute to the result. */
    start target
    jr     $ra
     addiu $v0,$a0,1
    finish target

    start direct_tail
    j      accu_integer_target
     addiu $a0,$a0,1
    finish direct_tail

    start indirect_tail
    jr     $a1
     addiu $a0,$a0,1
    finish indirect_tail

    start past_return
    beqz   $a0,1f
     nop
    jr     $ra
     ori   $v0,$zero,41
1:
    jr     $ra
     ori   $v0,$zero,42
    finish past_return

    /* Make a linked call first, then restore the original frame and
     * tail-jump. The reserved instruction guards unreachable fallthrough. */
    start tail_spill
    addiu  $sp,$sp,-16
    sd     $ra,8($sp)
    jal    accu_integer_target
     addiu $a0,$a0,1
    ld     $ra,8($sp)
    move   $a0,$v0
    j      accu_integer_target
     addiu $sp,$sp,16
    .word  0x70000000
    finish tail_spill

    /* The cold path resides after the only return and branches back to it.
     * Ordinary compiler block reordering can produce this layout. */
    start cold_behind_return
    beqz   $a0,1f
     ori   $v0,$zero,41
2:
    jr     $ra
     nop
1:
    b      2b
     ori   $v0,$zero,42
    .word  0x70000000
    finish cold_behind_return
