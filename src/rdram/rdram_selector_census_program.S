    .section .rodata.rdram_selector_program,"a",@progbits
    .set push
    .set noreorder
    .balign 4
    .globl rdram_selector_program,rdram_selector_word,rdram_selector_group,rdram_selector_program_end

    /* a0 is the selector base, a1 the preserved MI length and a2 SP DMEM.
     * The register values stay in CPU registers until the gate is clear. */
    .macro open
    lui     $t8,0xa430
    ori     $t9,$a1,0x2000
    ori     $a3,$a1,0x1000
    mfc0    $v0,$9
    .endm

    .macro select_upper
    sw      $t9,0($t8)
    sync
    .endm

    .macro clear_upper
    sw      $a3,0($t8)
    sync
    .endm

    .macro upper_word reg, offset
    select_upper
    lw      \reg,\offset($a0)
    clear_upper
    .endm

    .macro finish
    mfc0    $v1,$9
    sw      $v0,0($a2)
    sw      $v1,4($a2)
    sw      $t0,8($a2)
    sw      $t1,12($a2)
    sw      $t2,16($a2)
    sw      $t3,20($a2)
    jr      $ra
     sw     $t4,24($a2)
    .endm

rdram_selector_program:
    open
    /* IPL3 selects upper only for odd word indices. */
    lw      $t0,0($a0)
    upper_word $t1,4
    upper_word $t2,12
    lw      $t3,32($a0)
    upper_word $t4,36
    finish

rdram_selector_word:
    open
    /* MRD2 selects upper independently for every register. */
    upper_word $t0,0
    upper_word $t1,4
    upper_word $t2,12
    upper_word $t3,32
    upper_word $t4,36
    finish

rdram_selector_group:
    open
    select_upper
    lw      $t0,0($a0)
    lw      $t1,4($a0)
    lw      $t2,12($a0)
    lw      $t3,32($a0)
    lw      $t4,36($a0)
    clear_upper
    finish
rdram_selector_program_end:
    .set pop
