/* Cached VR4300 issuer. The isolated body retains the historical
 * opening MFC0, NOP, LW, dependent XOR and adjacent closing MFC0s. */
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"
#include "sp_read_residue_layout.h"

    .set noreorder
    .set noat
    .section .text.sp_read_phase,"ax",@progbits

    .balign 2048
    .globl accu_sp_read_phase_measure
    .ent accu_sp_read_phase_measure
accu_sp_read_phase_measure:
    /* a0: base, a1: requested phase, a2: body, a3: record.
       Preserve everything the phase and BANK gates need in registers. */
    addiu $sp,$sp,-80
    sd $ra,0($sp)
    sd $s0,8($sp)
    sd $s1,16($sp)
    sd $s2,24($sp)
    sd $s3,32($sp)
    sd $s4,40($sp)
    sd $s5,48($sp)
    sd $s6,56($sp)
    sd $s7,64($sp)
    move $s0,$a0
    move $s1,$a1
    move $s2,$a2
    move $s3,$a3
    lw $s4,SPRL_ORIGIN($a3)
    lw $s5,SPRL_AGE($a3)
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

    sru_refresh_poll 1024
    move $s6,$v0
    move $s7,$t7
    beqz $v1,.Lreturn
     lw $a2,16($t9)
    addu $t2,$s7,$s5
1:  mfc0 $t0,$9
    subu $t0,$t0,$t2
    bltz $t0,1b
     nop
    move $a0,$s0
    andi $t8,$s1,1
    sll $t8,$t8,8
    srl $t3,$s1,1
    or $t8,$t8,$t3
    lui $ra,%hi(.Lreturn)
    addiu $ra,$ra,%lo(.Lreturn)
    lui $t9,%hi(.Lpad+20)
    addiu $t9,$t9,%lo(.Lpad+20)
    move $a3,$s1
    accu_count_phase_jump $s4
.Lpad:
    .space 20,0
    b .Lopen
     nop
.Lopen:
    /* The third read is the original opening at the body entry.
       The eight cached slots give the 3/5-clock gate bracket. */
    mfc0 $t2,$9
    move $a3,$s3
    move $t9,$s0
    mfc0 $k0,$9
    nop
    nop
    jr $s2
     or $v1,$zero,$zero
.Lreturn:
    sw $s6,SPRL_EDGE($s3)
    sw $s7,SPRL_EDGE+4($s3)
    sw $a2,SPRL_RI($s3)
    lui $t9,0xa470
    lw $t0,16($t9)
    sw $t0,SPRL_RI+4($s3)
    ld $ra,0($sp)
    ld $s0,8($sp)
    ld $s1,16($sp)
    ld $s2,24($sp)
    ld $s3,32($sp)
    ld $s4,40($sp)
    ld $s5,48($sp)
    ld $s6,56($sp)
    ld $s7,64($sp)
    jr $ra
     addiu $sp,$sp,80
    .end accu_sp_read_phase_measure

    .macro finish value
    mfc0 $a1,$9
    mfc0 $t0,$9
    nop
    mfc0 $t1,$9
    sw $k0,0($a3)
    sw $v0,4($a3)
    sw $a1,8($a3)
    sw $t0,12($a3)
    sw \value,16($a3)
    sw $v1,20($a3)
    sw $t2,SPRL_WARM($a3)
    sw $t1,SPRL_CLOSE_TAIL($a3)
    ori $t1,$zero,1
    sw $t1,SPRL_DONE($a3)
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
