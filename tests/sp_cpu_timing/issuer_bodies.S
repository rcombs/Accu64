    .set noreorder
    .set nomacro

    .section .text.sp_cpu_measure_issuer,"ax",@progbits
    .balign 32
    .globl sp_cpu_measure_issuer
    .ent sp_cpu_measure_issuer
sp_cpu_measure_issuer:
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
    sync
    mfc0  $t3,$9
    nop
    nop
    sw    $t0,0($a3)
    sw    $t1,4($a3)
    sw    $t3,8($a3)
    sw    $v0,12($a3)
    lw    $ra,12($sp)
    jr    $ra
     addiu $sp,$sp,16
    .end sp_cpu_measure_issuer

    # Each step derives the next address from v0. LW supplies the next
    # offset, while SW consumes the just-incremented offset as its data.
    # All paths issue the same number of instructions without branches.
    .macro body name, steps, kind
    .balign 32
    .globl \name,\name\()_end
\name:
    or    $v0,$a0,$zero
    .rept \steps
    addu  $t2,$a1,$v0
    .if \kind == 1
    lw    $v0,0($t2)
    .else
    addiu $v0,$v0,4
    .endif
    .if \kind == 2
    sw    $v0,0($t2)
    .else
    nop
    .endif
    .endr
    jr    $ra
     xori $v0,$v0,0x3c59
\name\()_end:
    .endm

    .section .rodata.sp_cpu_issuer,"a",@progbits
    body issuer_sham_short,32,0
    body issuer_sham_long,96,0
    body issuer_load_short,32,1
    body issuer_load_long,96,1
    body issuer_store_short,32,2
    body issuer_store_long,96,2
