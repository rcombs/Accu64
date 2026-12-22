    .set noreorder
    .set nomacro

    .section .rodata.sp_absent_load,"a",@progbits
    .balign 32
    .globl accu_sp_rdram_absent_start, accu_sp_rdram_absent_load_slot, accu_sp_rdram_absent_end
accu_sp_rdram_absent_start:
    ori   $v0,$zero,0x749
1:
accu_sp_rdram_absent_load_slot:
    lw    $t2,0($a1)
    bne   $t2,$zero,2f
     addu $v0,$v0,$t2
    addiu $v0,$v0,23
    addiu $a0,$a0,-1
    bne   $a0,$zero,1b
     xori $v0,$v0,0x31a2
    jr    $ra
     xori $v0,$v0,0x842e
2:
    jr    $ra
     lui  $v0,0xffff
accu_sp_rdram_absent_end:
