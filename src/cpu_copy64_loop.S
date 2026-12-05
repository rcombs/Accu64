.set noreorder
.set noat
.set mips3
.section .text.accu_cpu_copy64_loop,"ax",@progbits
.align 5
.globl accu_cpu_copy64_loop
.ent accu_cpu_copy64_loop
accu_cpu_copy64_loop:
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
    sw    $t0, 0($a3)
    sw    $t1, 4($a3)
    sw    $t2, 8($a3)
    sw    $t5, 12($a3)
    sw    $t4, 16($a3)
    jr    $ra
     sw   $t3, 20($a3)
.end accu_cpu_copy64_loop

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
