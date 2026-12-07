    .set noreorder
    .set nomacro

    .section .text.sp_cpu_measure,"ax",@progbits
    .balign 32
    .globl sp_cpu_measure
    .ent sp_cpu_measure
sp_cpu_measure:
    addiu $sp,$sp,-16
    sw    $ra,12($sp)
    or    $t9,$a0,$zero
    or    $a0,$a1,$zero
    or    $a1,$a2,$zero
    mfc0  $t0,$9
    nop
    nop
    jalr  $t9
     nop
    mfc0  $t1,$9
    nop
    nop
    sw    $t0,0($a3)
    sw    $t1,4($a3)
    sw    $v0,8($a3)
    lw    $ra,12($sp)
    jr    $ra
     addiu $sp,$sp,16
    .end sp_cpu_measure

    # Position independent guest CPU instructions. The driver copies each
    # complete span to every execution address. Both sizes start on a line.
    .macro fetch name, pairs
    .balign 32
    .globl \name,\name\()_end
\name:
    or    $v0,$a0,$zero
    .rept \pairs
    addiu $v0,$v0,73
    xori  $v0,$v0,0x16ef
    .endr
    jr    $ra
     xori $v0,$v0,0xb985
\name\()_end:
    .endm

    .section .rodata.sp_cpu_fetch,"a",@progbits
    fetch sp_cpu_fetch_short,32
    fetch sp_cpu_fetch_long,96

    # The data path always executes from the same warm cached RDRAM.
    # Each load consumes the previous offset. The control has the same
    # slots and offset dependency with the load replaced by arithmetic.
    .macro data name, steps, load
    .balign 32
    .globl \name
\name:
    or    $v0,$a0,$zero
    .rept \steps
    addu  $t2,$a1,$v0
    .if \load
    lw    $v0,0($t2)
    .else
    addiu $v0,$v0,4
    .endif
    .endr
    jr    $ra
     xori $v0,$v0,0xd25c
    .endm

    .section .text.sp_cpu_data,"ax",@progbits
    data sp_cpu_load_short,32,1
    data sp_cpu_load_long,96,1
    data sp_cpu_alu_short,32,0
    data sp_cpu_alu_long,96,0
