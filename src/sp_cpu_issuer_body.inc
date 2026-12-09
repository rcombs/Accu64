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
