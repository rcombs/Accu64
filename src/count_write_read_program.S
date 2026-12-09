/* The five-slot opening witness and adjacent closing reads match the
 * original quiet read-return aperture. All scored LWs are in warmed code. */
    .set noreorder
    .set noat
    .section .text.count_write_read,"ax",@progbits
    .balign 4096
count_read_code:

    .macro read_return name, consumer
    .balign 32
    nop
    nop
    nop
    .globl \name
\name:
    mfc0 $26, $9
    nop
    nop
    nop
    nop
    mfc0 $2, $9
    nop
    lw $3, 0($25)
    .if \consumer == 0
    xor $3, $3, $0
    .elseif \consumer == 1
    xor $0, $0, $0
    .elseif \consumer == 2
    lw $15, 0($25)
    .else
    lw $15, 4($25)
    .endif
    mfc0 $4, $9
    mfc0 $28, $9
    jr $31
    nop
    .endm

    read_return accu_count_read_dependent, 0
    read_return accu_count_read_independent, 1
    read_return accu_count_read_same, 2
    read_return accu_count_read_next, 3

    .macro save_read offset
    sw $26, \offset+0($s0)
    sw $2, \offset+4($s0)
    sw $4, \offset+8($s0)
    sw $28, \offset+12($s0)
    sw $3, \offset+16($s0)
    sw $15, \offset+20($s0)
    .endm

    .balign 32
    .globl accu_count_read_trial
    .ent accu_count_read_trial
accu_count_read_trial:
    /* Fill both witnesses, the gate and the timed bodies without calling
     * other code between warm-up and measurement. */
    lui $t0,%hi(count_read_code)
    addiu $t0,$t0,%lo(count_read_code)
    lui $t1,%hi(count_read_code_end)
    addiu $t1,$t1,%lo(count_read_code_end)
0:
    cache 0x14,0($t0)
    addiu $t0,$t0,32
    bne $t0,$t1,0b
    nop
    sync

    addiu $sp, $sp, -96
    sd $31, 0($sp)
    sd $gp, 8($sp)
    sd $fp, 16($sp)
    sd $s0, 24($sp)
    sd $s1, 32($sp)
    sd $s2, 40($sp)
    sd $s3, 48($sp)
    sd $s4, 56($sp)
    sd $s5, 64($sp)
    sd $s6, 72($sp)
    sd $s7, 80($sp)
    move $s0, $a1
    move $s1, $a0
    lui $25, 0xa052
    move $15, $0

    jal accu_count_read_independent
    nop
    move $s2, $26
    move $s3, $2
    move $s4, $4
    move $s5, $28
    move $s6, $3
    /* With all operands resident, this shifts the next opening away from
     * the first phase for either of the usual 35/36-clock return times. */
    .rept 301
    nop
    .endr
    jal accu_count_read_independent
    nop
    save_read 24
    sw $s2, 0($s0)
    sw $s3, 4($s0)
    sw $s4, 8($s0)
    sw $s5, 12($s0)
    sw $s6, 16($s0)
    sw $0, 20($s0)
    lw $s2, 4($s1)              /* the matching write or NOP gate */
    lw $s3, 8($s1)              /* mask: running Count or fixed seed */
    lw $s4, 12($s1)             /* value added to the selected base */
    lw $s5, 16($s1)             /* number of padding slots */
    lw $s1, 0($s1)              /* timed body */
    /* Separate the timing anchors from the next RDRAM demand. */
    .rept 300
    nop
    .endr

    /* Slide the pre-write witness, then the remainder has one fixed flow. */
    lui $t0, %hi(1f)
    addiu $t0, $t0, %lo(1f)
    sll $t1, $s5, 2
    subu $t0, $t0, $t1
    jr $t0
    move $15, $0
    .rept 5
    nop
    .endr
1:
    mfc0 $s7, $9
    mfc0 $fp, $9
    and $s6, $s7, $s3
    addu $s6, $s6, $s4
    jalr $s2
    move $t0, $s6
    nop
    nop
    jalr $s1
    nop
    save_read 64
    sw $s7, 48($s0)
    sw $fp, 52($s0)
    sw $s6, 56($s0)

    /* Remove the artificial Count offset before returning, including the
     * lead from pre-write to the first gate and the restoration instructions. */
    mfc0 $t0, $9
    subu $t0, $t0, $s6
    addu $t0, $t0, $s7
    addiu $t0, $t0, 6
    jalr $s2
    nop
    mfc0 $t1, $9
    sw $t1, 60($s0)

    ld $31, 0($sp)
    ld $gp, 8($sp)
    ld $fp, 16($sp)
    ld $s0, 24($sp)
    ld $s1, 32($sp)
    ld $s2, 40($sp)
    ld $s3, 48($sp)
    ld $s4, 56($sp)
    ld $s5, 64($sp)
    ld $s6, 72($sp)
    ld $s7, 80($sp)
    jr $31
    addiu $sp, $sp, 96
    .end accu_count_read_trial

    .balign 32
    .globl accu_count_read_write
accu_count_read_write:
    mtc0 $t0, $9
    jr $31
    nop

    .balign 32
    .globl accu_count_read_nop
accu_count_read_nop:
    nop
    jr $31
    nop

    .balign 32
count_read_code_end:
    .org count_read_code + 4096
