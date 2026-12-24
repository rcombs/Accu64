    .section .rodata.accu64.after_scopes.final.196.pi_command_cut,"a",@progbits
    .balign 32
    .globl pdc_image, pdc_end, pdc_age, pdc_half, pdc_sample, pdc_terminal, pdc_save
    .globl pdc_paused_anchor, pdc_prime_jump
    .globl pdc_ram_prepare, pdc_ram_cold, pdc_ram_anchor_jump, pdc_ram_tags, pdc_ram_save_jump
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

pdc_ram_prepare:
    /* Equalize the physical warm-up before the original RI BANK gate.
       The hot visitor keeps this clean line, while the other visitors
       invalidate it before the destination-page prime and WR_LEN. */
    li      $t0,PDC_RAM_CACHED
    lw      $t3,0($t0)
    xor     $t3,$t3,$zero
pdc_ram_cold:
    cache   0x11,0($t0)
    mfc0    $t3,$28
    mfc0    $t4,$29
    cache   0x05,0($t0)
    nop
    nop
    mfc0    $t5,$28
    nop
    sw      $t5,PDC_TAG_BEFORE($s0)
    mtc0    $t3,$28
    mtc0    $t4,$29
pdc_ram_anchor_jump:
    b       pdc_ram_anchor_jump
     nop

pdc_ram_tags:
    /* Both Cause observations and their Count stamps are complete.
       Leave the original read stamps and dependent result untouched. */
    li      $t0,PDC_RAM_CACHED
    mfc0    $s1,$28
    mfc0    $t1,$29
    cache   0x05,0($t0)
    nop
    nop
    mfc0    $v1,$28
    nop
    sw      $v1,PDC_TAG_AFTER($s0)
    mtc0    $s1,$28
    mtc0    $t1,$29
pdc_ram_save_jump:
    b       pdc_ram_save_jump
     nop
    .org pdc_image + PDC_CODE_BYTES - PDC_CODE_BASE
pdc_end:
