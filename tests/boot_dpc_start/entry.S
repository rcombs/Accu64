#include "packet.h"

    .set noreorder
    .set noat
    .section .text.dpc_start_entry,"ax",@progbits
    .globl dpc_start_entry
    .type dpc_start_entry,@function
    .ent dpc_start_entry

    /* STATUS is the first MMIO read in each Count aperture. */
    .macro snapshot offset
        lw $t3, 12($t0)
        sw $t8, (\offset + 0)($k0)
        sw $t3, (\offset + 4)($k0)
        lw $t3, 0($t0)
        sw $t3, (\offset + 8)($k0)
        lw $t3, 4($t0)
        sw $t3, (\offset + 12)($k0)
        lw $t3, 8($t0)
        sw $t3, (\offset + 16)($k0)
        lw $t3, 16($t0)
        sw $t3, (\offset + 20)($k0)
        lw $t3, 8($t1)
        sw $t3, (\offset + 24)($k0)
        lw $t3, 16($t2)
        sw $t3, (\offset + 28)($k0)
        lw $t3, 0($t7)
        sw $t3, (\offset + 32)($k0)
        mfc0 $t8, $9
        nop
        nop
        sw $t8, (\offset + 36)($k0)
    .endm

dpc_start_entry:
    mfc0 $t8, $9
    lui $k0, %hi(dpc_entry_report + 0x20000000)
    addiu $k0, $k0, %lo(dpc_entry_report + 0x20000000)
    lui $t0, 0xa410           /* DPC registers */
    lui $t1, 0xa430           /* MI registers */
    lui $t2, 0xa404           /* SP status */
    lui $t7, 0xa408           /* SP PC */
    snapshot DPC_ENTRY_BEFORE

    mfc0 $t3, $12
    lui $t5, 0xa400
    lui $t6, 0xa440
    sw $t3, DPC_ENTRY_CP0_STATUS($k0)
    lw $t4, 8($t5)           /* Loader flags and TV/reset bytes in DMEM. */
    sw $t4, DPC_ENTRY_METADATA($k0)
    lw $t4, 0($t6)
    sw $t4, DPC_ENTRY_VI_CONTROL($k0)
    addiu $t4, $zero, 1      /* Unsuitable entry state. */
    andi $t3, $t3, 0x1f      /* Require kernel mode with IE, EXL and ERL clear. */
    bnez $t3, finish
     lw $t3, (DPC_ENTRY_BEFORE + 4)($k0)
    andi $t3, $t3, 0x747     /* No queued range, active command DMA, or XBUS/FREEZE/FLUSH. */
    bnez $t3, finish
     lw $t3, (DPC_ENTRY_BEFORE + 24)($k0)
    andi $t3, $t3, 0x21      /* Raw MI.SP and MI.DP clear. */
    bnez $t3, finish
     lw $t3, (DPC_ENTRY_BEFORE + 28)($k0)
    andi $t3, $t3, 0xd       /* HALT with the SP DMA queue empty. */
    addiu $t6, $zero, 1
    bne $t3, $t6, finish
     lw $t3, DPC_ENTRY_OPCODE($k0)

    lui $t6, 0x3c01
    ori $t6, $t6, 0x42c8     /* RSP LUI r1, 0x42C8. */
    sw $t6, 0x1000($t5)
    sw $t3, 0x1004($t5)      /* Canonical START, exact alias, or matched NOP. */
    addiu $t6, $zero, 0xd    /* RSP BREAK. */
    sw $t6, 0x1008($t5)
    sw $zero, 0($t7)
    sync
    addiu $t3, $zero, 0xa5   /* Clear HALT, BROKE, SSTEP and INTR_BREAK. */
    sw $t3, 16($t2)
    sync
    mfc0 $t5, $9

wait_for_break:
    lw $t3, 16($t2)
    andi $t3, $t3, 3
    addiu $t6, $zero, 3
    beq $t3, $t6, at_break
     mfc0 $t8, $9
    subu $t3, $t8, $t5
    sltiu $t3, $t3, DPC_ENTRY_SETTLE
    bnez $t3, wait_for_break
     nop
    addiu $t3, $zero, 2      /* Timeout: park the RSP before reporting. */
    sw $t3, 16($t2)
    sync
    b finish
     move $t4, $t3

at_break:
    snapshot DPC_ENTRY_AT_BREAK
    move $t5, $t8
wait_for_settle:
    mfc0 $t8, $9
    nop
    subu $t3, $t8, $t5
    sltiu $t3, $t3, DPC_ENTRY_SETTLE
    bnez $t3, wait_for_settle
     nop
    snapshot DPC_ENTRY_SETTLED
    move $t4, $zero

finish:
    sw $t4, DPC_ENTRY_OUTCOME($k0)
    sync
    addiu $k1, $zero, 1
    sw $k1, 8($k0)           /* Publish only after the final snapshot. */
    sync
    j _start
     nop
    .end dpc_start_entry

    .section .data.dpc_entry_report,"aw",@progbits
    .align 4
    .globl dpc_entry_report
    .type dpc_entry_report,@object
dpc_entry_report:
    .word DPC_ENTRY_MAGIC, DPC_ENTRY_VERSION, 0, -1, DPC_OPCODE
    .space DPC_ENTRY_SIZE - (5 * 4)
    .size dpc_entry_report, DPC_ENTRY_SIZE
