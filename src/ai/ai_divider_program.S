#include "ai_divider_layout.h"

    .set mips3
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.3.zz_ai_divider,"a",@progbits
    .balign 32
    .globl accu_ai_divider_program, accu_ai_divider_program_end
    .globl accu_ai_divider_dac_write, accu_ai_divider_bit_write
    .globl accu_ai_divider_first_status, accu_ai_divider_second_status

/* The DAC and BITRATE writes have independent SYNC-bracketed stamps.
   A middle Count sample closes the first STATUS read and opens the second.
   Keep the complete pair in registers until both reads have returned. */
accu_ai_divider_program:
    move    $v1,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,accu_ai_divider_program-1b
    addiu   $t1,$t0,accu_ai_divider_program_end-accu_ai_divider_program
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    lui     $a1,0xa450
    lw      $t6,AI_DIVIDER_DACRATE($a0)
    lw      $t7,AI_DIVIDER_BITRATE($a0)
    lw      $a2,AI_DIVIDER_DELAY($a0)
    mfc0    $t0,$9
accu_ai_divider_dac_write:
    sw      $t6,16($a1)
    sync
    mfc0    $t1,$9
    mfc0    $t2,$9
accu_ai_divider_bit_write:
    sw      $t7,20($a1)
    sync
    mfc0    $t3,$9
    sw      $t0,AI_DIVIDER_DAC_CLOCK($a0)
    sw      $t1,AI_DIVIDER_DAC_CLOCK+4($a0)
    sw      $t2,AI_DIVIDER_BIT_CLOCK($a0)
    sw      $t3,AI_DIVIDER_BIT_CLOCK+4($a0)
    addu    $a2,$a2,$t3
    addiu   $a3,$a0,AI_DIVIDER_TRACE
    ori     $t9,$zero,AI_DIVIDER_SAMPLES
3:  mfc0    $t0,$9
    subu    $t1,$t0,$a2
    bltz    $t1,3b
     nop
    .balign 32
4:  mfc0    $t0,$9
accu_ai_divider_first_status:
    lw      $t1,12($a1)
    mfc0    $t2,$9
accu_ai_divider_second_status:
    lw      $t3,12($a1)
    mfc0    $t4,$9
    sw      $t0,0($a3)
    sw      $t1,4($a3)
    sw      $t2,8($a3)
    sw      $t3,12($a3)
    sw      $t4,16($a3)
    addiu   $t9,$t9,-1
    bnez    $t9,4b
     addiu  $a3,$a3,AI_DIVIDER_PAIR_BYTES
    jr      $v1
     nop
    .balign 32
accu_ai_divider_program_end:
