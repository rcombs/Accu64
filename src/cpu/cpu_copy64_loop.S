#include "rdram/sru_refresh_poll.inc"
.set noreorder
.set noat
.set mips3
.section .text.accu_cpu_copy64_loop,"ax",@progbits
.align 5
.globl accu_cpu_copy64_loop
.ent accu_cpu_copy64_loop
accu_cpu_copy64_loop:
    /* Warm the entire launch and return path before sampling either edge.
       No stack or trace access between the anchor and dependent read. */
    la    $t0, accu_cpu_copy64_loop
    la    $t1, .Lcopy_end
7:  cache 0x14, 0($t0)
    addiu $t0, $t0, 32
    bne   $t0, $t1, 7b
     nop
    lw    $t8, 24($a3)
    lui   $t1, 0xa440
    beqz  $t8, .Lvisible
     lw   $t1, 16($t1)
    sru_refresh_poll
    beqz  $v1, .Lmiss
     addu $t8, $t8, $t7
8:  mfc0  $t0, $9
    subu  $t0, $t0, $t8
    bltz  $t0, 8b
     nop
    b     .Lcopy
     nop
.Lvisible:
    /* Require consecutive samples of halfline 190 and 192. */
    lui   $t9, 0xa440
    ori   $t8, $zero, 4096
    mfc0  $v0, $9
9:  mfc0  $t0, $9
    lw    $t1, 16($t9)
    mfc0  $t7, $9
    andi  $t2, $t1, 0x3fe
    addiu $t2, $t2, -190
    bnez  $t2, .Ledge
     addiu $t8, $t8, -1
    bnez  $t8, 9b
     move $v0, $t0
.Lmiss:
    jr    $ra
     move $v0, $zero
.Ledge:
    /* A missed preceding sample is not an edge bracket. */
    ori   $t3, $zero, 4095
    beq   $t8, $t3, .Lmiss
     nop
.Lcopy:
    move  $t8, $t1
    /* Both destination aliases enter the same body. A zero count measures
       the timestamp and SYNC sequence without an outstanding store. */
    /* Prepare the KSEG1 address of the last doubleword before timing.
       The zero-count control reads the preceding guard. */
    sll   $t5, $a2, 3
    addu  $t5, $t5, $a1
    lui   $t6, 0x2000
    or    $t5, $t5, $t6
    addiu $t5, $t5, -8
    beqz  $a2, 2f
     mfc0 $t0, $9
1:
    ld    $t3, 0($a0)
    addiu $a2, $a2, -1
    sd    $t3, 0($a1)
    addiu $a0, $a0, 8
    bnez  $a2, 1b
     addiu $a1, $a1, 8
2:
    mfc0  $t1, $9
    sync
    mfc0  $t2, $9
    /* SYNC alone is not a publication witness on the VR4300.
       Wait for the uncached read before taking its completion timestamp. */
    ld    $t3, 0($t5)
    dsrl32 $t4, $t3, 0
    mfc0  $t5, $9
    sw    $v0, 28($a3)
    sw    $t7, 32($a3)
    sw    $t8, 36($a3)
    ori   $v0, $zero, 1
    sw    $t0, 0($a3)
    sw    $t1, 4($a3)
    sw    $t2, 8($a3)
    sw    $t5, 12($a3)
    sw    $t4, 16($a3)
    jr    $ra
     sw   $t3, 20($a3)
.end accu_cpu_copy64_loop
.balign 32
.Lcopy_end:

/* The CPU interrupt mask and guarded exception recovery are owned by
   the caller. All measured code runs on data-cache indices disjoint
   from the two copy buffers. */
.balign 16
.globl accu_cpu_copy64_stack
.ent accu_cpu_copy64_stack
accu_cpu_copy64_stack:
    move  $t0, $sp
    addiu $sp, $a1, -32
    sd    $t0, 16($sp)
    sd    $ra, 24($sp)
    move  $t9, $a0
    jalr  $t9
     nop
    ld    $ra, 24($sp)
    ld    $sp, 16($sp)
    jr    $ra
     nop
.end accu_cpu_copy64_stack
