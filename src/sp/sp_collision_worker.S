/* Uncached CPU visitor during a resident SP program or a single DMA.
 * Only register operations and the explicit uncached accesses intervene
 * from launch through the last observation. No stack or SDK data. */
    .section .rodata.sp_collision,"a",@progbits
    .set noreorder
    .balign 32
    .globl sp_collision_worker
sp_collision_worker:
    addiu $8,$4,1024
1:  cache 0x14,0($4)
    addiu $4,$4,32
    bne $4,$8,1b
     nop

    /* Arguments at $5, results at $6. */
    lw $8,0($5)     /* launch register */
    lw $9,4($5)     /* launch value */
    lw $10,8($5)    /* local port */
    lw $11,12($5)   /* store data */
    lw $12,16($5)   /* nonzero for SW */
    lw $13,20($5)   /* STATUS or DMA_BUSY */
    lw $14,24($5)   /* optional delay */
    lui $15,0xa404
    sync
    /* Release HALT or launch DMA. Delay is in loop iterations.
     * The first tap feeds the address calculation for the visit. */
    sw $9,0($8)
    .rept 72
     nop
    .endr
    beqz $14,3f
     nop
2:  addiu $14,$14,-1
    bnez $14,2b
     nop
3:  lw $8,0($13)
    xor $9,$8,$8
    addu $10,$10,$9
    bnez $12,4f
     nop
    lw $11,0($10)
    b 5f
     nop
4:  sw $11,0($10)
    sync
    /* Observe the second tap before the independent STATUS read. */
5:  lw $9,0($13)
    lw $10,16($15)

    /* Wait for HALT and DMA idle. BREAK and final cursors are
     * independently checked by the caller after this bounded wait. */
    mfc0 $12,$9
    lui $14,3
6:  lw $13,16($15)
    andi $24,$13,13
    addiu $24,$24,-1
    beqz $24,7f
     mfc0 $25,$9
    subu $25,$25,$12
    sltu $25,$25,$14
    bnez $25,6b
     nop
7:  sw $8,0($6)
    sw $9,4($6)
    sw $10,8($6)
    sw $11,12($6)
    jr $31
     sw $13,16($6)
    .space 1024-(.-sp_collision_worker)
