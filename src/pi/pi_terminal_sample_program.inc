    .section .rodata.pi_terminal_sample,"a",@progbits
    .balign 32
    .globl ptm_image, ptm_end, ptm_offer, ptm_sample, ptm_status, ptm_cause, ptm_launch_phase
    .globl ptm_port_base, ptm_use, mie_version_read, mie_sp_base, mie_sp_start
    .globl ptb_gate, ptb_prime_wait, ptb_prime_read, ptb_prime_sham, ptb_post, ptb_record
ptm_image:
    /* a0 work, a1 copied image, a2 guarded DPC Count origin. */
    addiu $sp,$sp,-64
    sd    $s0,0($sp)
    sd    $s1,8($sp)
    sd    $s2,16($sp)
    sd    $s3,24($sp)
    sd    $s4,32($sp)
    sd    $s5,40($sp)
    sd    $s6,48($sp)
    sd    $s7,56($sp)
    move  $s0,$a0
    move  $k0,$a2
    move  $k1,$a1
    addiu $t1,$a1,PTM_CODE_BYTES
1:  cache 0x14,0($a1)
    addiu $a1,$a1,32
    bne   $a1,$t1,1b
     nop
    lw    $s2,PRD_LEAD($s0)
    lw    $s3,PRD_LENGTH($s0)
    lw    $s6,PRD_TAP_AGE($s0)
    lw    $s7,PRD_BANK($s0)
    lui   $s1,0xa470
    lui   $s5,1
ptm_port_base:
    lui   $v1,0xa460
    lui   $a0,0xa430
    mfc0  $t8,$9
    lw    $a3,0x10($s1)
    and   $t0,$a3,$s5
    beq   $t0,$s7,2f
     nop
    prd_edge .Lptm_exit
    move  $a3,$t6
2:  prd_edge .Lptm_exit
    sw    $t4,PRD_PRIOR($s0)
    sw    $t5,PRD_PRIOR+4($s0)
    sw    $t6,PRD_PRIOR+8($s0)
    move  $a3,$t6
    prd_edge .Lptm_exit
    sw    $t4,PRD_ANCHOR($s0)
    sw    $t5,PRD_ANCHOR+4($s0)
    sw    $t6,PRD_ANCHOR+8($s0)
    addu  $s2,$s2,$t5
ptb_gate:
    addiu $s2,$s2,-32
3:  mfc0  $t0,$9
    subu  $t0,$t0,$s2
    bltz  $t0,3b
     nop
ptm_launch_phase:
    ori   $a3,$zero,0
    addiu $t9,$k1,.Lptm_phase-ptm_image+20
    accu_count_phase_jump $k0
.Lptm_phase:
    .rept 5
    nop
    .endr
    b     .Lptm_launch
     nop

    /* Check the Count half and CPU/RCP residue at the actual launch.
       WR_LEN and SYNC use the same instructions as PRD1. */
    .balign 32
.Lptm_launch:
    mfc0  $t4,$9
    nop
    nop
    mfc0  $t5,$9
    nop
    nop
    nop
    nop
    mfc0  $a1,$9
ptm_offer:
    sw    $s3,12($v1)
    sync
    mfc0  $s2,$9

    /* Wait on Count only, then place the sample using straight-line
       padding. The target is in CPU clocks from the opening stamp
       (VR4300 User's Manual §6.3.3). From the second Count read
       below to the sample opening stamp is 24 clocks plus the pad. */
    andi  $t6,$s6,1
    srl   $a2,$s6,1
    addu  $a2,$a2,$a1
    addiu $t7,$a2,-24
    addiu $t9,$k1,.Lptm_tap-ptm_image
4:  mfc0  $t0,$9
    subu  $t0,$t0,$t7
    bltz  $t0,4b
     nop
    mfc0  $t1,$9
    nop
    nop
    mfc0  $t2,$9
    nop
    subu  $t1,$t2,$t1
    ori   $t3,$zero,2
    subu  $t1,$t3,$t1
    subu  $t2,$a2,$t2
    sll   $t2,$t2,1
    addu  $t2,$t2,$t6
    subu  $t2,$t2,$t1
    addiu $t2,$t2,-24
    sltiu $t0,$t2,64
    beqz  $t0,.Lptm_exit
     sll  $t2,$t2,2
    subu  $t9,$t9,$t2
    jr    $t9
     nop
    .rept 64
    nop
    .endr
.Lptm_tap:
    mfc0  $a3,$9
    nop
    nop
    mfc0  $s4,$9
    nop
    nop
    nop
    nop
    mfc0  $t8,$9
ptm_sample:
    lw    $v0,8($a0)
ptm_use:
    xor   $v0,$v0,$zero
    mfc0  $s6,$9
    nop
    nop
    mfc0  $s7,$9

    /* All stamps stay in registers until after the isolated read.
       Observe RI again only after the transfer has had time to settle. */
    sw    $t4,PRD_PHASE($s0)
    sw    $t5,PRD_PHASE+4($s0)
    sw    $a1,PRD_PHASE+8($s0)
    sw    $s2,PRD_OFFER_CLOSE($s0)
    sw    $a3,PRD_IRQ($s0)
    sw    $s4,PRD_IRQ+4($s0)
    sw    $s7,PRD_IRQ+8($s0)
    sw    $t8,PRD_TAP($s0)
    sw    $s6,PRD_TAP+4($s0)
    sw    $v0,PRD_TAP+8($s0)
    sltiu $t0,$s3,255
    /* PTB1 retargets this branch to record the prime after sampling. */
ptb_post:
    bnez  $t0,5f
     addiu $t7,$a1,2048
    addiu $t7,$a1,2600
5:  mfc0  $t0,$9
    subu  $t0,$t0,$t7
    bltz  $t0,5b
     nop
    mfc0  $t8,$9
    lw    $a3,0x10($s1)
    mfc0  $t5,$9
    sw    $t8,PRD_POST($s0)
    sw    $t5,PRD_POST+4($s0)
    sw    $a3,PRD_POST+8($s0)
    prd_edge .Lptm_exit
    sw    $t4,PRD_FOLLOW($s0)
    sw    $t5,PRD_FOLLOW+4($s0)
    sw    $t6,PRD_FOLLOW+8($s0)
    ori   $t0,$zero,1
    sw    $t0,PRD_DONE($s0)
.Lptm_exit:
    ld    $s0,0($sp)
    ld    $s1,8($sp)
    ld    $s2,16($sp)
    ld    $s3,24($sp)
    ld    $s4,32($sp)
    ld    $s5,40($sp)
    ld    $s6,48($sp)
    ld    $s7,56($sp)
    jr    $ra
     addiu $sp,$sp,64
ptm_status:
    lw    $v0,16($v1)
ptm_cause:
    mfc0  $v0,$13

    /* PTB1 patches the two branches around the unchanged PTM1 launch
       and sample. Read the stimulus address before priming. From the
       prime until the selected sample only cached code, registers and
       the original PI offer are accessed. Count keeps both the sham
       and the RAM read on the original phase-gated launch schedule. */
ptb_prime_wait:
    lw    $s4,PRD_TAP_ADDR($s0)
    addiu $t7,$s2,-72
    lui   $s5,0x2d7e
    ori   $s5,$s5,0x2d7e
.Lptb_wait:
    mfc0  $t0,$9
    subu  $t0,$t0,$t7
    bltz  $t0,.Lptb_wait
     nop
    mfc0  $t8,$9
ptb_prime_read:
    lw    $s5,0($s4)
    xor   $s5,$s5,$zero
    mfc0  $t6,$9
    mthi  $t8
    mtlo  $t6
    b     3b
     addiu $s2,$s2,-32

ptb_record:
    mfhi  $t4
    mflo  $t5
    sw    $t4,PRD_CLOCK_BYTES($s0)
    sw    $t5,PRD_CLOCK_BYTES+4($s0)
    sw    $s5,PRD_CLOCK_BYTES+8($s0)
    lui   $s5,1
    b     5b
     addiu $t7,$a1,2048

ptb_prime_sham:
    or    $s5,$s5,$zero
    .org ptm_image + PTM_CODE_BYTES
ptm_end:

/* MIE1 replaces individual instructions at the existing PTM1 PCs. */
mie_version_read:
    lw    $v0,4($a0)
mie_sp_base:
    lui   $v1,0xa404
mie_sp_start:
    sw    $s3,16($v1)
