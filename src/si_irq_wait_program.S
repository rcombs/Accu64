    .set noreorder
    .set noat

    .macro wait_program name, read_count
    .section .text.\name,"ax",@progbits
    .balign 4
    .globl \name
    .ent \name
\name:
1:
    .if \read_count
    mfc0   $t0,$9
    .else
    nop
    .endif
    lw     $v0,0($a0)
    bnez   $v0,2f
     addiu $a1,$a1,-1
    bnez   $a1,1b
     nop
2:
    jr     $ra
     nop
    .end \name
    .endm

    wait_program accu_si_wait_gpr,0
    wait_program accu_si_wait_count,1
