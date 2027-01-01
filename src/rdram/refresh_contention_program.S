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

    .section .rodata.accu_refresh_load,"a",@progbits
    .balign 32
    .globl accu_refresh_ring_image
accu_refresh_ring_image:
    /* a0 = upper BANK bracket, a1 = cached block records,
     * a2 = automatic, a3 = long and short launch delays.
     * Warm the entire image and every trace line before taking the
     * reference. No stack, code refills or other cached data follow. */
    li $t9,REFRESH_DEVICE_CODE
    addiu $t7,$t9,REFRESH_RING_CODE_BYTES
1:  cache 0x14,0($t9)
    addiu $t9,$t9,32
    bne $t9,$t7,1b
     nop
    addiu $t7,$a1,REFRESH_RING_BLOCKS*REFRESH_RING_STRIDE
    move $t9,$a1
1:  sw $zero,0($t9)
    addiu $t9,$t9,16
    bne $t9,$t7,1b
     nop
    /* With refresh paused, wait ten lines plus 60 Count from the
     * guard. With refresh enabled, bracket a fresh toggle and aim
     * inside the following burst, well clear of the RI polls. */
    addiu $t9,$a0,REFRESH_RING_FIRST
    li $a0,REFRESH_RING_BASE
    lw $t0,1008($a0)
    lui $t6,0xa470
    lui $t5,1
    lw $t2,16($t6)
    beqz $a2,.Lplan
     li $t8,512
2:  lw $t3,16($t6)
    mfc0 $t9,$9
    xor $t4,$t3,$t2
    and $t4,$t4,$t5
    bnez $t4,3f
     addiu $t8,$t8,-1
    bnez $t8,2b
     nop
    jr $ra
     move $v0,$zero
3:  addiu $t9,$t9,REFRESH_RING_PERIOD-5
.Lplan:
    subu $t8,$t7,$a1
    sltiu $t8,$t8,REFRESH_RING_LONG*REFRESH_RING_STRIDE+1
    beqz $t8,4f
     andi $t8,$a3,65535
    srl $t8,$a3,16
4:  mfc0 $t2,$9
    subu $t2,$t2,$t9
    bltz $t2,4b
     nop
    /* The last node supplies the first pointer. Its dependent use
     * synchronizes the enabled arm to the RAM release. Read BANK
     * only on the quiet side of the release, outside the taps. */
    mfc0 $v0,$9
    lw $t0,1008($a0)
    or $t0,$t0,$zero
    mfc0 $v1,$9
    .rept 40
     nop
    .endr
    lw $t1,16($t6)
    sw $t1,80($a1)
    sw $v0,72($a1)
    sw $v1,76($a1)
    /* Absolute one-line quiet cadence. Re-anchor each enabled block
     * two lines later, allowing 42 Count for the stalled primer. */
    beqz $a2,6f
     addiu $t9,$t9,REFRESH_RING_PERIOD
    addiu $t9,$v1,2*REFRESH_RING_PERIOD-42
    move $t2,$t8
5:  addiu $t2,$t2,-1
    bnez $t2,5b
     nop
    b 7f
     nop
6:  .rept 7
    nop
    .endr
7:
    /* Three clocks between Count samples recover each half. All
     * stores hit the preloaded trace. The dependent OR completes
     * the eighth word before the next tap. */
    .macro ring_tap off
    mfc0 $t2,$9
    nop
    nop
    mfc0 $t3,$9
    sw $t2,\off($a1)
    sw $t3,\off+4($a1)
    .endm
    ring_tap 0
    .irp n,8,16,24,32,40,48,56,64
    .if \n == 56
    subu $t4,$t7,$a1
    sltiu $t4,$t4,REFRESH_RING_LONG*REFRESH_RING_STRIDE+1
    beqz $t4,8f
     nop
    .endif
    .rept 8
    lw $t0,0($t0)
    .endr
    or $t0,$t0,$zero
    ring_tap \n
    .endr
8:  lw $t1,16($t6)
    sw $t1,84($a1)
    sw $t0,88($a1)
    addiu $a1,$a1,REFRESH_RING_STRIDE
    bne $a1,$t7,.Lplan
     nop
    jr $ra
     li $v0,1
    .org accu_refresh_ring_image+REFRESH_RING_CODE_BYTES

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
