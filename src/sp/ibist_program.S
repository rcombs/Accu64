/* Four arguments: image base, first command, optional replacement, result.
 * Warm the entire image. No stack or RAM traffic until the final stamp.
 * N64brew SP_IBIST (rev 5955): CHECK 24576 Count, GO 184320 Count.
 * Replace well inside the initial zero phase (6144 Count). */
    .section .rodata.ibist,"a",@progbits
    .set noreorder
    .balign 32
    .globl ibist_image
ibist_image:
    addiu $8,$4,256
1:  cache 0x14,0($4)
    addiu $4,$4,32
    bne $4,$8,1b
     nop
    lui $8,0xa408
    lui $9,5
    mfc0 $10,$9
    sw $5,4($8)
    lw $11,4($8)
    mfc0 $12,$9
    move $13,$10
    move $14,$12
    beqz $6,3f
     move $15,$11
2:  mfc0 $13,$9
    subu $2,$13,$10
    sltiu $2,$2,4608
    bnez $2,2b
     nop
    sw $6,4($8)
    lw $15,4($8)
    mfc0 $14,$9
3:  move $24,$14
4:  mfc0 $25,$9
    lw $3,4($8)
    mfc0 $4,$9
    andi $2,$3,4
    bnez $2,5f
     subu $2,$4,$10
    sltu $2,$2,$9
    bnez $2,4b
     move $24,$25
5:  sw $10,0($7)
    sw $11,4($7)
    sw $12,8($7)
    sw $13,12($7)
    sw $14,16($7)
    sw $15,20($7)
    sw $24,24($7)
    sw $4,28($7)
    jr $31
     sw $3,32($7)
    .space 256-(.-ibist_image)
