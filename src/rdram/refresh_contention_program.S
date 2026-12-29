#include "refresh_contention.h"
#include "cpu/count_phase_gate.inc"
    .set noreorder

    .macro refresh_ring_turn
    .rept 8
    lw $t0,0($t0)
    .endr
    lw $a3,16($t6)
    srl $t7,$a3,16
    andi $t7,$t7,1
    xor $t4,$t4,$t7
    addu $t5,$t5,$t4
    move $t4,$t7
    addiu $t1,$t1,-1
    .endm

    .section .text.accu_refresh_load,"ax",@progbits
    .balign 32
    .globl accu_refresh_load
    .ent accu_refresh_load
accu_refresh_load:
    /* a1 is the absolute Count target from the rising BANK bracket.
     * Both arms warm the same ring, gate and measurement lines. */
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
    lui $t9,%hi(refresh_launch_gate)
    addiu $t9,$t9,%lo(refresh_launch_gate)
    cache 0x14,0($t9)
    cache 0x14,32($t9)
    lui $t6,0xa470
    move $t5,$zero
    li $t1,256
    b refresh_launch_gate
     nop
    .balign 32
refresh_launch_gate:
    mfc0 $t8,$9
    subu $t8,$a1,$t8
    slti $t7,$t8,16
    bnez $t7,.Lrefresh_load_late
     nop
2:  mfc0 $t8,$9
    subu $t8,$t8,$a1
    bltz $t8,2b
     nop
    b refresh_count_begin
     nop
.Lrefresh_load_late:
    jr $ra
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
    /* Observe refresh progress often enough to witness individual bank
     * transitions. This matched CSR traffic is part of both timing arms. */
    refresh_ring_turn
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

    .section .rodata.accu_refresh_hot,"a",@progbits
    .balign 32
    .globl accu_refresh_hot_image,accu_refresh_hot_end,accu_refresh_hot_turn,accu_refresh_hot_port
accu_refresh_hot_image:
    /* Set up all live operands before warming. Both observer choices
       use the same LW instruction and the same warmed ring lines. */
    lw $t1,REFRESH_HOT_TRIPS($a2)
    lw $t5,REFRESH_HOT_POST($a2) /* Saved Count origin, overwritten after the run. */
    move $t0,$a0
    move $a0,$a3
    srl $a3,$a1,8
    andi $a1,$a1,255
    li $t8,64
1:  lw $t0,0($t0)
    addiu $t8,$t8,-1
    bnez $t8,1b
     nop
    move $t8,$ra
    bal 2f
     nop
2:  addiu $t9,$ra,accu_refresh_hot_image-2b
    addiu $t7,$t9,REFRESH_HOT_CODE_BYTES
4:  cache 0x14,0($t9)
    addiu $t9,$t9,32
    bne $t9,$t7,4b
     nop
    move $ra,$t8
    beqz $a1,5f
     nop
6:  addiu $a1,$a1,-1
    nop
    nop
    bnez $a1,6b
     nop
5:  bnez $a3,.Lhot_gate_setup
     addiu $a3,$a3,-1
    move $t6,$a0
    b 3f
     move $t5,$zero
.Lhot_gate_setup:
    addiu $t9,$t9,.Lhot_gate+20-accu_refresh_hot_end
    accu_count_phase_jump $t5
.Lhot_gate:
    .rept 5
    nop
    .endr
    /* Match the shared gate's 54-clock path to the first Count read. */
    .rept 7
    nop
    .endr
    move $t6,$a0
    b 3f
     move $t5,$zero
    /* Keep the legacy opening Count word on an I-cache line boundary.
       Two Count samples three clocks apart identify the opening half. */
    .balign 32
    .space 20
3:  mfc0 $v1,$9
    nop
    nop
    mfc0 $t2,$9
    nop
    nop
    lw $v0,16($t6)
    srl $t4,$v0,16
    andi $t4,$t4,1
accu_refresh_hot_turn:
.Lhot_loop:
    refresh_ring_turn
    .set accu_refresh_hot_port,accu_refresh_hot_turn+32
    bnez $t1,.Lhot_loop
     nop
    sync
    mfc0 $t3,$9
    nop
    nop
    mfc0 $t8,$9
    lui $t6,0xa470
    mfc0 $t9,$9
    lw $t1,16($t6)
    mfc0 $t7,$9
    sw $v1,REFRESH_HOT_OPEN($a2)
    sw $t2,REFRESH_HOT_OPEN+4($a2)
    sw $t3,REFRESH_HOT_CLOSE($a2)
    sw $t8,REFRESH_HOT_CLOSE+4($a2)
    sw $t9,REFRESH_HOT_POST($a2)
    sw $t7,REFRESH_HOT_POST+4($a2)
    sw $t1,REFRESH_HOT_POST+8($a2)
    sw $t5,REFRESH_HOT_CHANGES($a2)
    sw $v0,REFRESH_HOT_FIRST($a2)
    sw $a3,REFRESH_HOT_LAST($a2)
    jr $ra
     sw $t0,REFRESH_HOT_POINTER($a2)
    .org accu_refresh_hot_image+REFRESH_HOT_CODE_BYTES
accu_refresh_hot_end:
