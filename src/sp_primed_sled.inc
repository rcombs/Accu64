    .balign 32
    .globl accu_upr_sled, accu_upr_sled_end, accu_upr_prime_lw, accu_upr_prior_lw, accu_upr_ori
    .globl accu_upr_prime_base
accu_upr_sled:
    lw      $t8,SIM_PRIOR($s0)
accu_upr_prime_base:
    lui     $t0,0xa044
    mfc0    $s3,$9
accu_upr_prime_lw:
    lw      $a2,0x180($t0)       /* Select the physical priming page in this slot. */
    addu    $a2,$a2,$zero
    mfc0    $s5,$9
    nop
    nop

    nop
    mfc0    $t4,$9
accu_upr_prior_lw:
    lw      $t9,0($t8)           /* Same PC and brackets as SIE1. */
    addu    $t9,$t9,$zero
    mfc0    $t5,$9
    sw      $t4,SIM_PRIOR+4($s0)
    sw      $t5,SIM_PRIOR+8($s0)
    sw      $t9,SIM_PRIOR+12($s0)
accu_upr_sled_end:
    .if accu_upr_sled_end - accu_upr_sled != 4 * UPR_SLED_WORDS
    .error "UPR1 sequence must fit the final two sled lines"
    .endif

accu_upr_ori:
    ori     $t9,$zero,0x39a8
