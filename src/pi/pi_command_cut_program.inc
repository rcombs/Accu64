    .section .rodata.accu64.after_scopes.final.196.pi_command_cut,"a",@progbits
    .balign 32
    .globl pdc_image, pdc_end, pdc_age, pdc_half, pdc_sample, pdc_terminal, pdc_save
    .globl pdc_paused_anchor, pdc_prime_jump
pdc_image:
    /* Normalize the half at the deadline loop using the measured half
       of the read's closing timestamp. The read's stall can be odd. */
    subu    $t0,$t4,$t7
    beqz    $t0,1f
     nop
    nop
1:
pdc_age:
    addiu   $s1,$s3,0
    pds_wait
pdc_half:
    b       .Lpdc_aperture
     nop
    nop
.Lpdc_aperture:
    mfc0    $t8,$9
    mfc0    $t9,$9
pdc_sample:
    mfc0    $s2,$13
    mfc0    $s1,$9
    mfc0    $v1,$9

    /* Keep the independent observation in registers through the terminal
       poll. Its result never selects a different timed path. */
    addiu   $a2,$s3,8192
pdc_terminal:
4:  mfc0    $t1,$9
    mfc0    $v0,$13
    mfc0    $t2,$9
    andi    $t0,$v0,0x400
    bnez    $t0,2f
     subu   $t0,$t2,$a2
    bltz    $t0,4b
     move   $a3,$t1
2:  sw      $t8,PDC_STAMPS($s0)
    sw      $t9,PDC_STAMPS+4($s0)
    sw      $s1,PDC_STAMPS+8($s0)
    sw      $v1,PDC_STAMPS+12($s0)
    sw      $s2,PDC_CAUSE($s0)
pdc_save:
    b       pdc_save
     nop

pdc_paused_anchor:
    lw      $t2,PDC_TARGET($s0)
    lui     $t0,0xa470
3:  mfc0    $t3,$9
    subu    $t3,$t3,$t2
    bltz    $t3,3b
     nop
pdc_prime_jump:
    b       pdc_prime_jump
     lw     $s7,16($t0)
    .org pdc_image + PDC_CODE_BYTES - PDC_CODE_BASE
pdc_end:
