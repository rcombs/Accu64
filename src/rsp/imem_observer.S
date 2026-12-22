#include "imem_observer.h"
    .set noreorder
    .set noat
    .section .text.accu_imem_observe,"ax",@progbits
    .balign 32
    .globl accu_imem_observe
    .ent accu_imem_observe
accu_imem_observe:
    addiu $sp,$sp,-80
    sd $s0,0($sp)
    sd $s1,8($sp)
    sd $s2,16($sp)
    sd $s3,24($sp)
    sd $s4,32($sp)
    sd $s5,40($sp)
    sd $s6,48($sp)
    sd $s7,56($sp)
    sd $fp,64($sp)
    sd $ra,72($sp)
    lw $a1,IO_PERIOD($a0)
    lw $a2,IO_DELAY($a0)
    lw $a3,IO_CPU_PAD($a0)
    la $t0,accu_imem_observe
    la $t1,.Lobserver_end
1:  cache 0x14,0($t0)
    addiu $t0,$t0,32
    sltu $t3,$t0,$t1
    bnez $t3,1b
     nop
    lui $t0,0xa404
    lui $t1,0xa440
    lui $t2,0xa430
    move $t5,$zero
    move $t6,$zero
    move $t8,$zero
    move $t9,$zero
    move $s2,$zero
    move $s3,$zero
    move $s7,$zero
    move $fp,$zero
    move $at,$zero
    mfc0 $s6,$9
    li $v1,1875000            /* 40 ms setup timeout, refresh enabled. */
2:  lw $t3,0x10($t1)
    andi $t3,$t3,0x3fe
    li $t4,190
    beq $t3,$t4,3f
     nop
    mfc0 $t3,$9
    nop
    nop
    subu $t3,$t3,$s6
    sltu $t3,$t3,$v1
    bnez $t3,2b
     nop
    b .Lobserver_timeout
     nop
3:  mfc0 $s0,$9
    nop
    nop
    lw $t3,0x10($t1)
    mfc0 $s1,$9
    andi $t3,$t3,0x3fe
    li $t4,192
    beq $t3,$t4,4f
     nop
    subu $t3,$s1,$s6
    sltu $t3,$t3,$v1
    bnez $t3,3b
     nop
    b .Lobserver_timeout
     nop
4:  /* RI is sampled with SP still halted, never during DMA. */
    lui $t3,0xa470
    lw $t3,0x10($t3)
    /* Keep RI and edge timestamps in registers until after cursor capture. */
    dsll32 $t3,$t3,0
    dsll32 $s0,$s0,0
    dsrl32 $s0,$s0,0
    or $s0,$s0,$t3
    mfc0 $t4,$9
    nop
    nop
5:  mfc0 $t3,$9
    nop
    nop
    subu $t3,$t3,$t4
    sltu $t3,$t3,$a2
    bnez $t3,5b
     nop
    lw $t3,0x10($t1)
    dsll32 $t3,$t3,0
    dsll32 $s1,$s1,0
    dsrl32 $s1,$s1,0
    or $s1,$s1,$t3
    andi $t3,$a3,0x200
    beqz $t3,8f
     nop
    sw $zero,0($t1)          /* Stop the prepared, vertically empty VI. */
    sync
    lw $t3,0($t1)
    bnez $t3,.Lobserver_timeout
     nop
8:
    li $t1,0xb2d
    move $a2,$zero            /* Previous observation upper bound. */
    andi $t3,$a3,15
    sll $t3,$t3,2
    la $v1,.Lpad_end
    subu $v1,$v1,$t3
    jr $v1
     nop
    .rept 15
    nop
    .endr
.Lpad_end:
    srl $a3,$a3,8             /* Optional constant-body observer. */
    li $v1,IO_HANDOFF_TICKS
    mfc0 $s4,$9
    nop
    nop
    mfc0 $s5,$9
    nop
    nop
    b .Lobserver_start
     nop
    .balign 32
.Lobserver_start:
    mfc0 $s6,$9
    nop
    nop
    sw $t1,0x10($t0)
.Lobserver_loop:
    mfc0 $t3,$9
    nop
    nop
    subu $t4,$t3,$s6
    sltu $t3,$t4,$v1
    beqz $t3,.Lobserver_handoff
     nop
    beqz $a1,.Lobserver_loop
     nop
    subu $t3,$t4,$t9
    sltu $t3,$t3,$a1
    bnez $t3,.Lobserver_loop
     nop
    move $t9,$t4
    lw $t5,0x10($t0)
    lw $t6,0x04($t0)
    lw $t7,0x08($t2)
    mfc0 $t3,$9
    or $at,$at,$t7
    addiu $t8,$t8,1
    subu $t3,$t3,$s6
    bnez $a3,.Lobserver_events_done
     nop
    andi $t7,$t5,4
    beqz $t7,6f
     nop
    bnez $s3,6f
     nop
    move $s2,$a2
    move $s3,$t3
6:  andi $t7,$t5,12
    li $v0,12
    bne $t7,$v0,7f
     nop
    bnez $fp,7f
     nop
    move $s7,$a2
    move $fp,$t3
7:
.Lobserver_events_done:
    b .Lobserver_loop
     move $a2,$t3
.Lobserver_handoff:
    mfc0 $ra,$9
    nop
    nop
    lw $v0,0x10($t0)         /* Same boundary witness in every arm. */
    /* All output stores and stack reads follow the critical interval. */
    sw $s0,IO_EDGE_LO($a0)
    dsrl32 $t3,$s0,0
    sw $t3,IO_RI_BEFORE($a0)
    sw $s1,IO_EDGE_HI($a0)
    dsrl32 $t3,$s1,0
    sw $t3,IO_BEAM($a0)
    sw $s4,IO_STAMP0($a0)
    sw $s5,IO_STAMP1($a0)
    sw $s6,IO_START($a0)
    sw $ra,IO_FINISH($a0)
    sw $v0,IO_STATUS($a0)
    sw $t8,IO_POLLS($a0)
    sw $s2,IO_BUSY_LO($a0)
    sw $s3,IO_BUSY_HI($a0)
    sw $s7,IO_FULL_LO($a0)
    sw $fp,IO_FULL_HI($a0)
    sw $at,IO_IRQ($a0)
    sw $t6,IO_DRAM($a0)
    b .Lobserver_return
     sw $zero,IO_FAILURE($a0)
.Lobserver_timeout:
    li $v0,1
    sw $v0,IO_FAILURE($a0)
    sw $zero,IO_START($a0)
.Lobserver_return:
    ld $s0,0($sp)
    ld $s1,8($sp)
    ld $s2,16($sp)
    ld $s3,24($sp)
    ld $s4,32($sp)
    ld $s5,40($sp)
    ld $s6,48($sp)
    ld $s7,56($sp)
    ld $fp,64($sp)
    ld $ra,72($sp)
    jr $ra
     addiu $sp,$sp,80
.Lobserver_end:
    .end accu_imem_observe
