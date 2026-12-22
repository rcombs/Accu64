#define wait_program accu_imem_wait_overwrite_wait_program
#define wait_break_end accu_imem_wait_overwrite_wait_break_end
#define wait_copied_word accu_imem_wait_overwrite_wait_copied_word
#include "../../tests/imem_wait_overwrite/layout.h"

    .section .rodata.imem_wait_overwrite,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 16
    .globl wait_program, wait_break_end, wait_copied_word
wait_program:
    .org wait_program + SLOT_PC
    mfc0    $17, $6          /* Resident token is the actual DMA_BUSY read. */
    jr      $31
     nop

    .org wait_program + DRIVER_PC
    lw      $2, MAILBOX + 0($0)
    lw      $3, MAILBOX + 4($0)
    lw      $14, MAILBOX + 8($0)
    ori     $16, $0, SLOT_PC
    ori     $26, $0, COPIED_TOKEN
    beq     $3, $0, launch_sled
     ori    $1, $0, 0
    ori     $4, $0, RAW_LOCAL
    mtc0    $4, $0
    mtc0    $2, $1
    addiu   $4, $0, -2
    mtc0    $4, $2
    ori     $4, $0, DRAINED
    bne     $3, $4, launch_sled
     nop
wait_for_drain:
    mfc0    $4, $6
    bne     $4, $0, wait_for_drain
     nop
launch_sled:
    jr      $14
     nop

    .org wait_program + SLED_PC
    .org wait_program + LOOP_PC
visit_slot:
    addiu   $1, $1, 1
    mfc0    $8, $6
    mfc0    $9, $1
    mfc0    $10, $0
    mfc0    $11, $2
    mfc0    $12, $1
    mfc0    $13, $6
    jalr    $31, $16
     nop
    mfc0    $18, $6
    mfc0    $19, $1
    mfc0    $20, $0
    mfc0    $21, $2
    mfc0    $22, $1
    mfc0    $23, $6
    addiu   $25, $1, -1
    bne     $25, $0, classify
     nop
    sw      $17, MAILBOX + OUT_FIRST_TOKEN($0)
classify:
    bne     $17, $26, seen_resident
     ori    $24, $0, MAILBOX + FIRST_COPY
    b       save_bracket
     sw     $1, MAILBOX + OUT_COPY_RANK($0)
seen_resident:
    ori     $24, $0, MAILBOX + LAST_RESIDENT
    sw      $1, MAILBOX + OUT_RESIDENT_RANK($0)
save_bracket:
    sw      $8, 0($24)
    sw      $9, 4($24)
    sw      $10, 8($24)
    sw      $11, 12($24)
    sw      $12, 16($24)
    sw      $13, 20($24)
    sw      $18, 24($24)
    sw      $19, 28($24)
    sw      $20, 32($24)
    sw      $21, 36($24)
    sw      $22, 40($24)
    sw      $23, 44($24)
    /* Continue only if the slot actually executed the resident BUSY read
     * and returned 1. The new token exits even if DMA is still busy. */
    ori     $25, $0, 1
    bne     $17, $25, finish
     sltiu  $25, $1, VISIT_LIMIT
    bne     $25, $0, visit_slot
     nop
finish:
    sw      $1, MAILBOX + OUT_VISITS($0)
    sw      $17, MAILBOX + OUT_LAST_TOKEN($0)
    break   0
wait_break_end:
    .org wait_program + IMEM_BYTES
wait_copied_word:
    ori     $17, $0, COPIED_TOKEN
    .set pop
