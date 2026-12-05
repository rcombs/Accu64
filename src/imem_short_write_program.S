#include "imem_short_write.h"

    .section .rodata
    .set noreorder
    .set noat
    .balign 4
    .globl accu_imem_short_write_begin
    .globl accu_imem_short_write_end
accu_imem_short_write_begin:
    lw      $8, ISW_SOURCE($0)
    ori     $9, $0, ISW_LOCAL
    addiu   $10, $0, -2
    mtc0    $9, $0
    mtc0    $8, $1
    mtc0    $10, $2                /* 256 × 4096, aligned skip 4088. */
    lw      $8, ISW_DESTINATION($0)
    mtc0    $0, $0                 /* DMEM local source 0. */
    mtc0    $8, $1
    mfc0    $9, $4
    mfc0    $10, $1
    mtc0    $0, $3                 /* One outgoing eight-byte row. */
    mfc0    $8, $4
    sw      $9, ISW_BEFORE($0)
    sw      $10, ISW_OWNER($0)
    sw      $8, ISW_AFTER($0)
    lw      $8, ISW_REPLACEMENT($0)
    lw      $9, ISW_REPLACEMENT + 4($0)
    sw      $8, 0($0)
    sw      $9, 4($0)
    mfc0    $10, $4
    sw      $10, ISW_MUTATED($0)
1:  mfc0    $10, $4
    andi    $10, $10, 0x80         /* CPU requests BREAK after DMA and publication. */
    beq     $10, $0, 1b
     nop
    break   0
accu_imem_short_write_end:
