    .section .rodata.pi_refresh_guard,"a",@progbits
    .balign 32
    .globl prg_image, prg_offer, prg_read, prg_poll, prg_sham, pgw_poll
    .globl prg_schedule, pgw_schedule
    .globl pgk_anchor_return, pgk_prime
prg_image:
    /* a0 pinned clock record, a1 copied image, a2 guarded DPC origin. */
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
    addiu $t1,$a1,PRG_CODE_BYTES
1:  cache 0x14,0($a1)
    addiu $a1,$a1,32
    bne   $a1,$t1,1b
     nop
    lw    $s2,PRD_LEAD($s0)
    lw    $s3,PRD_LENGTH($s0)
    lw    $s4,PRD_TAP_ADDR($s0)
    lw    $s6,PRD_TAP_AGE($s0)
    lw    $s7,PRD_BANK($s0)
    lui   $s1,0xa470
    lui   $s5,1
    lui   $v1,0xa460
    lui   $a0,0xa430
    b     .Lprg_anchor
     addiu $a0,$a0,8

    /* Keep the PRD1 offer and dependent LW PCs. Six padding slots
       keep the phase gate's final Count stamp 54 clocks from its
       reference, while the three stamps immediately before WR_LEN
       retain the consecutive PRD1 shape. */
    .org prg_image + (prd_offer-prd_image) - 36
.Lprg_launch:
    .rept 6
    nop
    .endr
    mfc0  $t4,$9
    mfc0  $t5,$9
    mfc0  $a1,$9
prg_offer:
    sw    $s3,12($v1)
    sync
    mfc0  $s2,$9
    b     prg_schedule
     addiu $a2,$a1,4095

    .org prg_image + (prd_read-prd_image) - 4
.Lprg_tap_open:
    mfc0  $t8,$9
prg_read:
    lw    $s4,0($s4)
    xor   $s4,$s4,$zero
    mfc0  $s6,$9
    nop
    nop
    mfc0  $t9,$9
    bltz  $s3,.Lprg_record
     nop
    .balign 32
    pi_raw_poll prg_poll
    sw    $a1,PRD_IRQ($s0)
    sw    $t2,PRD_IRQ+4($s0)
    sw    $v0,PRD_IRQ+8($s0)

.Lprg_record:
    sw    $t4,PRD_PHASE($s0)
    sw    $t5,PRD_PHASE+4($s0)
    addiu $t1,$a2,-4095
    sw    $t1,PRD_PHASE+8($s0)
    sw    $s2,PRD_OFFER_CLOSE($s0)
    sw    $t8,PRD_TAP($s0)
    sw    $s6,PRD_TAP+4($s0)
    sw    $s4,PRD_TAP+8($s0)
    sw    $a3,PRG_OPEN0($s0)
    sw    $v1,PRG_OPEN1($s0)
    sw    $t9,PRG_CLOSE1($s0)
    sw    $s7,PRG_CAUSE($s0)

    /* Start the following RI bracket after the isolated read and drain.
       Both arms wait to the same BANK-relative target. */
    addiu $t7,$s5,3150
2:  mfc0  $t0,$9
    subu  $t0,$t0,$t7
    bltz  $t0,2b
     lui  $s5,1
    mfc0  $t8,$9
    lw    $a3,0x10($s1)
    mfc0  $t5,$9
    sw    $t8,PRD_POST($s0)
    sw    $t5,PRD_POST+4($s0)
    sw    $a3,PRD_POST+8($s0)
    prd_edge .Lprg_exit
    sw    $t4,PRD_FOLLOW($s0)
    sw    $t5,PRD_FOLLOW+4($s0)
    sw    $t6,PRD_FOLLOW+8($s0)
    ori   $t0,$zero,1
    sw    $t0,PRD_DONE($s0)
.Lprg_exit:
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

.Lprg_anchor:
    mfc0  $t8,$9
    lw    $a3,0x10($s1)
    and   $t0,$a3,$s5
    beq   $t0,$s7,3f
     nop
    prd_edge .Lprg_exit
    move  $a3,$t6
3:  prd_edge .Lprg_exit,1
    sw    $t4,PRD_PRIOR($s0)
    sw    $t5,PRD_PRIOR+4($s0)
    sw    $t6,PRD_PRIOR+8($s0)
    move  $a3,$t6
    prd_edge .Lprg_exit,3
    sw    $t4,PRG_EXTRA($s0)
    sw    $t5,PRG_EXTRA+4($s0)
    sw    $t6,PRG_EXTRA+8($s0)
    move  $a3,$t6
    prd_edge .Lprg_exit,5
    sw    $t4,PRG_EXTRA+12($s0)
    sw    $t5,PRG_EXTRA+16($s0)
    sw    $t6,PRG_EXTRA+20($s0)
    move  $a3,$t6
    prd_edge .Lprg_exit
    sw    $t4,PRD_ANCHOR($s0)
    sw    $t5,PRD_ANCHOR+4($s0)
    sw    $t6,PRD_ANCHOR+8($s0)
    move  $s5,$t5
pgk_anchor_return:
    addu  $s2,$s2,$s5
    addiu $s2,$s2,-32
.Lprg_launch_gate:
4:  mfc0  $t0,$9
    subu  $t0,$t0,$s2
    bltz  $t0,4b
     nop
    move  $a3,$zero
    addiu $t9,$k1,.Lprg_phase-prg_image+20
    accu_count_phase_jump $k0
.Lprg_phase:
    .rept 5
    nop
    .endr
    b     .Lprg_launch
     nop

prg_schedule:
    /* Target a CPU clock relative to the start of the closing anchor
       Count tick. The warmed runway is independent of WR_LEN's return.
       VR4300 User's Manual §6.3.3 defines Count's half-rate cadence. */
    andi  $t6,$s6,1
    srl   $t7,$s6,1
    addu  $t7,$t7,$s5
.Lprg_open_wait:
    addiu $s7,$t7,-24
    addiu $t9,$k1,.Lprg_tap_stamps-prg_image
5:  mfc0  $t0,$9
    subu  $t0,$t0,$s7
    bltz  $t0,5b
     nop
    mfc0  $t1,$9
    nop
    nop
    mfc0  $t2,$9
    nop
    subu  $t1,$t2,$t1
    ori   $t3,$zero,2
    subu  $t1,$t3,$t1
    subu  $t2,$t7,$t2
    sll   $t2,$t2,1
    addu  $t2,$t2,$t6
    subu  $t2,$t2,$t1
    addiu $t2,$t2,-22
    sltiu $t0,$t2,64
    beqz  $t0,.Lprg_exit
     sll  $t2,$t2,2
    subu  $t9,$t9,$t2
    jr    $t9
     nop
    .rept 64
    nop
    .endr
.Lprg_tap_stamps:
    mfc0  $a3,$9
    nop
    nop
    mfc0  $v1,$9
    b     .Lprg_tap_open
     mfc0 $s7,$13
prg_sham:
    nop
    .balign 32
pgw_poll:
    /* Use the pre-LW Cause stamp as a lower bound when it was
       clear. Cause.IP2 polling adds no external memory requester.
       Sample raw MI only after a positive Cause or timeout. */
    andi  $t0,$s7,0x400
    bnez  $t0,.Lpgw_wait
     nop
    move  $a1,$t8
    addiu $a1,$a1,-1
    .balign 32
.Lpgw_wait:
    mfc0  $t0,$9
    mfc0  $v0,$13
    sll   $t1,$v0,21
    mfc0  $t2,$9
    subu  $t3,$a2,$t0
    or    $t1,$t1,$t3
    bgezl $t1,.Lpgw_wait
     move $a1,$t0
    lw    $v0,0($a0)
    sw    $a1,PRD_IRQ($s0)
    sw    $t2,PRD_IRQ+4($s0)
    b     .Lprg_record
     sw   $v0,PRD_IRQ+8($s0)

pgw_schedule:
    /* Round the anchor-relative target forward by at most two Count
       ticks. Match the DPC-relative RCP phase as well as the CPU half.
       The divide runs well before the register-only opening runway. */
    andi  $t6,$s6,1
    srl   $t7,$s6,1
    addu  $t7,$t7,$s5
    subu  $t0,$t7,$k0
    ori   $t1,$zero,3
    divu  $zero,$t0,$t1
    mfhi  $t2
    subu  $t0,$t1,$t2
    sltiu $t2,$t2,1
    addiu $t2,$t2,-1
    and   $t0,$t0,$t2
    b     .Lprg_open_wait
     addu $t7,$t7,$t0

pgk_prime:
    /* The different-device control opens its own page after the last
       anchor poll's refresh hold and before the same PGW1 schedule. */
    lw    $t0,PGK_PRIME_PORT($s0)
    addiu $t1,$s5,PGK_PRIME_AGE
1:  mfc0  $t2,$9
    subu  $t2,$t2,$t1
    bltz  $t2,1b
     nop
    mfc0  $t8,$9
    lw    $t0,0($t0)
    xor   $t0,$t0,$zero
    mfc0  $t9,$9
    sw    $t8,PGK_PRIME($s0)
    sw    $t9,PGK_PRIME+4($s0)
    sw    $t0,PGK_PRIME+8($s0)
    addu  $s2,$s2,$s5
    b     .Lprg_launch_gate
     addiu $s2,$s2,-32
    .org prg_image + PRG_CODE_BYTES
