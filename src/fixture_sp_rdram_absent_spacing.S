    .set noreorder
    .set nomacro

    .section .rodata.sp_absent_spacing,"a",@progbits
    .balign 32
    .globl accu_sp_rdram_absent_spacing_start, accu_sp_rdram_absent_spacing_spaced, accu_sp_rdram_absent_spacing_load_slot, accu_sp_rdram_absent_spacing_end

    /* The same eight issue slots and LW PC in both loops. Only three
       independent slots move across the zero check and its delay slot. */
    .macro body spaced
    ori   $v0,$zero,0x749
1:
    .if !\spaced
accu_sp_rdram_absent_spacing_load_slot:
    .endif
    lw    $t2,0($a1)
    .if \spaced
    addiu $v0,$v0,23
    addiu $a0,$a0,-1
    nop
    .endif
    bne   $t2,$zero,2f
     addu $v0,$v0,$t2
    .if !\spaced
    addiu $v0,$v0,23
    addiu $a0,$a0,-1
    nop
    .endif
    bne   $a0,$zero,1b
     xori $v0,$v0,0x31a2
    jr    $ra
     xori $v0,$v0,0x842e
2:
    jr    $ra
     lui  $v0,0xffff
    .endm

accu_sp_rdram_absent_spacing_start:
    body 0
accu_sp_rdram_absent_spacing_end:
    .balign 32
accu_sp_rdram_absent_spacing_spaced:
    body 1
