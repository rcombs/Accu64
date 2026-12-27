/* Accu64's ELF entry observer. RDK's entry point still starts the C runtime. */
#include "scope_mailbox.h"

    .set noreorder
    .set noat
    .section .text.accu64_boot_entry,"ax",@progbits
    .align 2
    .globl accu64_boot_entry
    .type accu64_boot_entry,@function
    .ent accu64_boot_entry

#define BOOT_WORD(slot, name, operation, address) .equ entry_ ## name, (4 * slot)
#include "boot_fields.inc"
#undef BOOT_WORD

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

    /* Stage 3 has drained PI, SP and the normal SI boot-end operation.
       Admit the cold NTSC startup scopes before the BSS scan or SDK. */
    lui $t1, 0x00ff
    ori $t1, $t1, 0xff00
    lw $t0, entry_flags_metadata($k0)
    lui $t2, 1            /* TV_NTSC == 1, RESET_COLD == 0 */
    and $t0, $t0, $t1
    bne $t0, $t2, .Lbss
     lw $t0, entry_cp0_status($k0)
    andi $t0, $t0, 0x1f   /* kernel, IE/EXL/ERL clear */
    bnez $t0, .Lbss
     lw $t0, entry_pi_status($k0)
    andi $t0, $t0, 3      /* PI DMA_BUSY or IO_BUSY */
    bnez $t0, .Lbss
     nop
    li $t0, 0xb0001000 + ACCU_ROM_PAYLOAD_BYTES - ACCU_SCOPE_CONFIG_BYTES
    lw $a0, 8($t0)
    beqz $a0, .Lbss
     nop
    lw $t1, 0($t0)
    li $t2, ACCU_SCOPE_CONFIG_MAGIC
    bne $t1, $t2, .Lbss
     lw $t1, 4($t0)
    addiu $t2, $zero, ACCU_SCOPE_CONFIG_VERSION
    bne $t1, $t2, .Lbss
     lw $a1, 12($t0)
    addiu $sp, $sp, -48
    sd $ra, 40($sp)
    jal accu_services_boot_scope
     nop
    ld $ra, 40($sp)
    addiu $sp, $sp, 48

.Lbss:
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
