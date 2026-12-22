#define cursor_program accu_rsp_wrapped_cursor_cursor_program
#define cursor_after_break accu_rsp_wrapped_cursor_cursor_after_break
#define cursor_program_end accu_rsp_wrapped_cursor_cursor_program_end
#include "../../tests/rsp_wrapped_cursor/layout.h"

    .section .rodata.rsp_wrapped_cursor,"a",@progbits
    .balign 8
    .set push
    .set noreorder
    .set noat
    .globl cursor_program, cursor_after_break, cursor_program_end
cursor_program:
    lw      $2, INPUT_SOURCE($0)
    lw      $3, INPUT_LENGTH($0)
    ori     $4, $0, LOCAL_START
    ori     $5, $0, SAMPLE_START
    ori     $6, $0, SAMPLES
    mtc0    $4, $0
    mtc0    $2, $1
    mtc0    $3, $2
1:
    mfc0    $8, $6
    mfc0    $9, $1
    mfc0    $10, $0
    mfc0    $11, $1
    mfc0    $12, $6
    sw      $8, 0($5)
    sw      $9, 4($5)
    sw      $10, 8($5)
    sw      $11, 12($5)
    sw      $12, 16($5)
    addiu   $6, $6, -1
    bne     $6, $0, 1b
     addiu  $5, $5, SAMPLE_BYTES

    ori     $4, $0, 0x10
    mtc0    $4, $4          /* Notify the CPU without stopping DMA or the RSP. */
2:
    mfc0    $4, $6
    bne     $4, $0, 2b
     nop
    mfc0    $9, $0
    mfc0    $10, $1
    sw      $9, OUTPUT_LOCAL($0)
    sw      $10, OUTPUT_DRAM($0)
    ori     $4, $0, DONE_TOKEN
    sw      $4, OUTPUT_DONE($0)
    break   0
cursor_after_break:
cursor_program_end:
    .set pop
