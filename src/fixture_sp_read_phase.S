/* Cached VR4300 issuer. The isolated body retains the historical
 * opening MFC0, NOP, LW, dependent XOR and adjacent closing MFC0s. */
    .set noreorder
    .set noat
    .section .text.sp_read_phase,"ax",@progbits

    .balign 2048
    .globl accu_sp_read_phase_measure
    .ent accu_sp_read_phase_measure
accu_sp_read_phase_measure:
    /* a0: base, a1: requested selector phase, a2: body, a3: record */
    lui $t0,%hi(accu_sp_read_phase_measure)
    addiu $t0,$t0,%lo(accu_sp_read_phase_measure)
    lui $t1,%hi(read_phase_end)
    addiu $t1,$t1,%lo(read_phase_end)
0:
    cache 0x14,0($t0)
    addiu $t0,$t0,32
    bne $t0,$t1,0b
     nop
    sync
    move $t9,$a0
    andi $t4,$a1,1
    srl $t3,$a1,1
    lui $t5,0xaaaa
    ori $t5,$t5,0xaaab
    addiu $t6,$zero,120
    addiu $t7,$zero,6
1:
    mfc0 $t0,$9
    or $t1,$t0,$zero
    subu $t2,$t0,$t1
    multu $t0,$t5
    mfhi $t1
    srl $t1,$t1,1
    sll $v1,$t1,1
    addu $t1,$t1,$v1
    subu $v1,$t0,$t1
    xor $t1,$v1,$t3
    xor $v0,$t2,$t4
    or $t1,$t1,$v0
    beq $t1,$zero,3f
     addiu $t6,$t6,-1
    addiu $t7,$t7,-1
    bne $t7,$zero,2f
     nop
    addiu $t7,$zero,6
2:
    bne $t6,$zero,1b
     nop
3:
    sll $t8,$t2,8
    or $t8,$t8,$v1
    sll $t1,$t1,16
    or $t8,$t8,$t1
    mfc0 $k0,$9
    nop
    nop
    jr $a2
     or $v1,$zero,$zero
    .end accu_sp_read_phase_measure

    .macro finish value
    mfc0 $a1,$9
    mfc0 $t0,$9
    sw $k0,0($a3)
    sw $v0,4($a3)
    sw $a1,8($a3)
    sw $t0,12($a3)
    sw \value,16($a3)
    sw $v1,20($a3)
    jr $ra
     sw $t8,24($a3)
    .endm

    .balign 32
    .globl accu_sp_read_phase_one
accu_sp_read_phase_one:
    mfc0 $v0,$9
    nop
    lw $v1,0($t9)
    xor $v1,$v1,$zero
    finish $v1

    .macro train name, steps, load
    .balign 32
    .globl \name
\name:
    mfc0 $v0,$9
    nop
    .if \load
    lw $t7,0($t9)
    .else
    addiu $t7,$v1,4
    .endif
    nop
    addu $t9,$a0,$t7
    .if \load
    lw $v1,0($t9)
    .else
    addiu $v1,$t7,4
    .endif
    nop
    addu $t9,$a0,$v1
    .rept \steps-2
    .if \load
    lw $v1,0($t9)
    .else
    addiu $v1,$v1,4
    .endif
    nop
    addu $t9,$a0,$v1
    .endr
    finish $t7
    .endm

    train accu_sp_read_phase_pair,2,1
    train accu_sp_read_phase_train,32,1
    train accu_sp_read_phase_pair_sham,2,0
    train accu_sp_read_phase_train_sham,32,0
    .balign 32
read_phase_end:
    /* All candidate bodies and the issuer occupy distinct cache lines. */
    .org accu_sp_read_phase_measure + 2048
