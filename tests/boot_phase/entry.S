    .set noreorder
    .section .text.boot_phase_entry,"ax",@progbits
    .globl boot_phase_entry
    .ent boot_phase_entry
boot_phase_entry:
    mfc0 $t0, $9
    lui $t1, 0xa440
    lui $t2, %hi(boot_phase_elf + 0x20000000)
    addiu $t2, $t2, %lo(boot_phase_elf + 0x20000000)
    sw $t0, 0($t2)
    lw $t3, 16($t1)           /* VI_CURRENT first */
    sw $t3, 8($t2)
    lw $t3, 0($t1)
    sw $t3, 12($t2)
    lw $t3, 12($t1)
    sw $t3, 16($t2)
    lw $t3, 24($t1)
    sw $t3, 20($t2)
    lw $t3, 28($t1)
    sw $t3, 24($t2)
    lw $t3, 20($t1)
    sw $t3, 28($t2)
    lw $t3, 32($t1)
    sw $t3, 32($t2)
    lui $t1, 0xa430
    lw $t3, 8($t1)
    sw $t3, 36($t2)
    mfc0 $t3, $12
    lui $t1, 0xa400
    sw $t3, 40($t2)
    lw $t3, 8($t1)
    sw $t3, 44($t2)
    mfc0 $t0, $9
    nop
    sw $t0, 4($t2)
    j _start
     sync
    .end boot_phase_entry

    .section .data.boot_phase_elf,"aw",@progbits
    .align 4
    .globl boot_phase_elf
boot_phase_elf:
    .space 48
