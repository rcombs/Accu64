#include "rdram_fixtures.h"
#include "sp_ram_turnaround_layout.h"

    .set push
    .set noreorder
    .section .rodata.sp_ram_turnaround,"a",@progbits
    .balign 32
    .globl srt_body,srt_templates
srt_body:
    lw      $t0,SRT_ROUNDS($a0)
    lw      $t2,SRT_EXPECTED($a0)
    li      $a1,SRT_DATA
    li      $t4,SRT_START_WORD
    li      $t5,SRT_TAIL_FIRST
    li      $t6,SRT_TAIL_LAST
    li      $t7,SRT_ALU_WORD
    or      $v0,$zero,$zero
    or      $v1,$zero,$zero
    .org srt_body + SRT_LOOP - 8
    mfc0    $a2,$9
     nop
    .org srt_body + SRT_LOOP
1:
    /* First SW, four movable ALU slots and three more memory slots.
       The target and branch delay slot stay put across all treatments. */
    .rept 4 + SRT_GAP_SLOTS
    nop
    .endr
    xor     $t9,$t3,$t2
    or      $v0,$v0,$t9
    addiu   $t0,$t0,-1
    bnez    $t0,1b
     nop
    mfc0    $a3,$9
    sync
    mfc0    $t8,$9
    /* VR4300 manual ch. 16, SYNC, and §4.9. Timestamp the independent
       ordered load and its dependent consume after the SYNC marker. */
    lw      $t9,4($a1)
    or      $t9,$t9,$zero
    mfc0    $t1,$9
    sw      $a2,SRT_OPEN($a0)
    sw      $a3,SRT_CLOSE($a0)
    sw      $t8,SRT_SYNCED($a0)
    sw      $t1,SRT_DRAINED($a0)
    sw      $t3,SRT_LAST($a0)
    sw      $v0,SRT_MISMATCH($a0)
    sw      $v1,SRT_MOVED($a0)
    jr      $ra
     sw     $t9,SRT_DRAIN_WORD($a0)
    .org srt_body + SRT_CODE_BYTES

srt_templates:
    or      $zero,$a1,$t4
    sw      $t4,4($a1)
    or      $t3,$t7,$zero
    lw      $t3,4($a1)
    lw      $t3,8($a1)
    or      $zero,$a1,$t5
    sw      $t5,0($a1)
    or      $zero,$a1,$t6
    sw      $t6,0($a1)
    addiu   $v1,$v1,1
    .set pop
