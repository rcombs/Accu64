#define fetch_program accu_imem_first_fetch_fetch_program
#define fetch_break_end accu_imem_first_fetch_fetch_break_end
#include "../../tests/imem_first_fetch/layout.h"

    .section .rodata.imem_first_fetch,"a",@progbits
    .set push
    .set noreorder
    .balign 16
    .globl fetch_program, fetch_break_end
fetch_program:
    .org fetch_program + DRIVER_PC
    lw      $8, MAILBOX + 0($0)     /* Private RDRAM source. */
    lw      $9, MAILBOX + 4($0)     /* Resident, active, or drained. */
    lw      $14, MAILBOX + 8($0)    /* Entry into the neutral NOP sled. */
    lw      $15, MAILBOX + 12($0)   /* Producer pair. */
    beq     $9, $0, launch_sled
     ori    $11, $0, 1
    ori     $10, $0, 0x1000
    mtc0    $10, $0
    mtc0    $8, $1
    addiu   $10, $0, -2            /* 256 × 4 KiB, aligned 4,088-byte skip. */
    mtc0    $10, $2
    ori     $10, $0, DRAINED
    bne     $9, $10, launch_sled
     nop
wait_drain:
    mfc0    $10, $6
    bne     $10, $0, wait_drain
     nop
launch_sled:
    jr      $14
     nop

    .macro pair
        sll $12, $11, 4
        sll $11, $11, 6
        jr  $13
         nop
    .endm

    .org fetch_program + SAME_PC
    pair
    .org fetch_program + SPLIT_PC
    pair

    /* Zero-filled IMEM supplies the same straight-line schedule at all entry points. */
    .org fetch_program + SLED_PC
    .org fetch_program + CALL_PC
    mfc0    $8, $1
    mfc0    $9, $0
    mfc0    $16, $6
    mfc0    $17, $5
    mfc0    $18, $1
    jalr    $13, $15
     nop
    mfc0    $19, $1
    mfc0    $20, $0
    mfc0    $21, $6
    mfc0    $22, $5
    mfc0    $23, $1
    sw      $8,  MAILBOX + 16($0)
    sw      $9,  MAILBOX + 20($0)
    sw      $16, MAILBOX + 24($0)
    sw      $17, MAILBOX + 28($0)
    sw      $18, MAILBOX + 32($0)
    sw      $19, MAILBOX + 36($0)
    sw      $20, MAILBOX + 40($0)
    sw      $21, MAILBOX + 44($0)
    sw      $22, MAILBOX + 48($0)
    sw      $23, MAILBOX + 52($0)
    sw      $12, MAILBOX + 56($0)
    sw      $11, MAILBOX + 60($0)
    break   0
fetch_break_end:
    .org fetch_program + IMEM_BYTES
    .set pop
