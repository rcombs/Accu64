/* Accu64's ELF entry observer. libdragon's entry point still starts the C runtime. */
    .set noreorder
    .set noat
    .section .text.accu64_boot_entry,"ax",@progbits
    .align 2
    .globl accu64_boot_entry
    .type accu64_boot_entry,@function
    .ent accu64_boot_entry

    .macro read_first_count slot, unused
        sw $k1, (4 * \slot)($k0)
    .endm

    .macro read_cp0 slot, reg
        mfc0 $k1, \reg
        nop
        nop
        sw $k1, (4 * \slot)($k0)
    .endm

    .macro read_gpr slot, reg
        sw \reg, (4 * \slot)($k0)
    .endm

    .macro read_mmio slot, address
        lui $k1, ((\address) >> 16)
        lw $k1, ((\address) & 0xffff)($k1)
        sw $k1, (4 * \slot)($k0)
    .endm

accu64_boot_entry:
    mfc0 $k1, $9
    /* Use the uncached alias of our initialized ELF data, with no stack. */
    lui $k0, %hi(accu_boot_entry_words + 0x20000000)
    addiu $k0, $k0, %lo(accu_boot_entry_words + 0x20000000)
#define BOOT_WORD(slot, name, operation, address) read_ ## operation slot, address
#include "boot_fields.inc"
#undef BOOT_WORD
    sync
    lui $k1, (ACCU_BOOT_ENTRY_STAMP >> 16)
    ori $k1, $k1, (ACCU_BOOT_ENTRY_STAMP & 0xffff)
    sw $k1, (4 * ACCU_BOOT_ENTRY_WORDS)($k0)
    sync

    /* Record what IPL3 left in BSS before making it safe for constructors. */
    la $t0, __bss_start + 0x20000000
    la $t1, __bss_end + 0x20000000
    move $t2, $zero
    beq $t0, $t1, 2f
     move $t3, $t0
1:
    lw $t4, 0($t0)
    addiu $t0, $t0, 4
    bne $t0, $t1, 1b
     or $t2, $t2, $t4
2:
    la $t0, accu_boot_bss_bits + 0x20000000
    sw $t2, 0($t0)
    beqz $t2, 4f
     nop
3:
    sw $zero, 0($t3)
    addiu $t3, $t3, 4
    bne $t3, $t1, 3b
     nop
4:
    sync
    j _start
     nop
    .end accu64_boot_entry
