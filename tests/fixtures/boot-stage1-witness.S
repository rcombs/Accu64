    .set noreorder
    .section .boot,"ax",@progbits
    .globl _start
_start:
    lui $t0, 0xa400
    addiu $t0, $t0, 0x10
    lui $t1, 0xa010
    addiu $t2, $t1, 4
    addiu $t3, $t0, 60
1:
    lw $t4, 0($t0)
    addiu $t0, $t0, 4
    sw $t4, 0($t2)
    bne $t0, $t3, 1b
     addiu $t2, $t2, 4
    sync
    lui $t4, 0x4143
    ori $t4, $t4, 0x5550
    sw $t4, 0($t1)
    sync
2:
    b 2b
     nop
