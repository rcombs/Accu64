#include "refresh_contention.h"
    .set noreorder
    .section .text.accu_refresh_load,"ax",@progbits
    .balign 32
    .globl accu_refresh_load
    .ent accu_refresh_load
accu_refresh_load:
    /* Same resident body for both RI enable states and address aliases.
     * Warm the private ring before taking the last MMIO phase witness. */
    move $t0,$a0
    li $t8,64
1:  lw $t0,0($t0)
    addiu $t8,$t8,-1
    bnez $t8,1b
     nop
    lui $t9,%hi(refresh_count_begin)
    addiu $t9,$t9,%lo(refresh_count_begin)
    cache 0x14,0($t9)
    cache 0x14,32($t9)
    cache 0x14,64($t9)
    cache 0x14,96($t9)
    lui $t6,0xa470
    move $t5,$zero
    li $t1,256
    beqz $a1,3f
     nop
2:  addiu $a1,$a1,-1
    nop
    nop
    bnez $a1,2b
     nop
3:  b refresh_count_begin
     nop
    .balign 32
refresh_count_begin:
    mfc0 $t2,$9
    nop
    nop
    lw $v0,16($t6)
    srl $t4,$v0,16
    andi $t4,$t4,1
4:
    .rept 8
    lw $t0,0($t0)
    .endr
    /* Observe refresh progress often enough to witness individual bank
     * transitions. This matched CSR traffic is part of both timing arms. */
    lw $a3,16($t6)
    srl $t7,$a3,16
    andi $t7,$t7,1
    xor $t4,$t4,$t7
    addu $t5,$t5,$t4
    move $t4,$t7
    addiu $t1,$t1,-1
    bnez $t1,4b
     nop
    sync
    mfc0 $t3,$9
    nop
    nop
    subu $t9,$t3,$t2
    sw $t2,REFRESH_SAMPLE_START($a2)
    sw $t9,REFRESH_SAMPLE_LOWER($a2)
    sw $t9,REFRESH_SAMPLE_UPPER($a2)
    sw $t5,REFRESH_SAMPLE_EDGES($a2)
    sw $v0,REFRESH_SAMPLE_BEFORE($a2)
    sw $a3,REFRESH_SAMPLE_AFTER($a2)
    jr $ra
     sw $t0,REFRESH_SAMPLE_VALUE($a2)
    .end accu_refresh_load
