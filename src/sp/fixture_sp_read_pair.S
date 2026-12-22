#include "sp_read_pair_layout.h"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_srg_cpu, accu_srg_cpu_end, accu_srg_release
accu_srg_cpu:
    /* Warm every line of the stackless sampler before releasing the RSP. */
    move    $t0,$a1
    addiu   $t1,$a1,accu_srg_cpu_end-accu_srg_cpu
1:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    /* Keep refresh outside the primer and timed DMA. No RI accesses
       follow the edge until BREAK and the settling interval. */
    sru_refresh_poll
    beqz    $v1,.Lmiss
     subu   $t1,$t7,$v0
    sltiu   $t1,$t1,96
    beqz    $t1,.Lmiss
     addiu  $t9,$t7,192
.Lsettle:
    mfc0    $t0,$9
    nop
    subu    $t0,$t0,$t9
    bltz    $t0,.Lsettle
     sltiu  $t1,$t0,8
    beqz    $t1,.Lmiss
     nop
    lui     $t0,0xa404
    ori     $t7,$zero,1
    mfc0    $t1,$9
accu_srg_release:
    sw      $t7,16($t0)
    mfc0    $t2,$9
    move    $t3,$t2
    move    $t4,$t2
2:
    mfc0    $t5,$9
    mfc0    $t7,$13
    mfc0    $t6,$9
    andi    $t8,$t7,0x400
    bnez    $t8,3f
     subu   $t9,$t6,$t2
    sltiu   $t8,$t9,SRG_CPU_LIMIT
    move    $t3,$t5
    bnez    $t8,2b
     move   $t4,$t6
3:
    sw      $t1,0($a0)
    sw      $t2,4($a0)
    sw      $t3,8($a0)
    sw      $t4,12($a0)
    sw      $t5,16($a0)
    sw      $t6,20($a0)
    jr      $ra
     move   $v0,$t7
.Lmiss:
    jr      $ra
     move   $v0,$zero
    .balign 32,0
accu_srg_cpu_end:

    .globl accu_srg_rsp, accu_srg_setup, accu_srg_late, accu_srg_break, accu_srg_rsp_end
accu_srg_rsp:
    lw      $s0,SRG_ARG_SOURCE($zero)
    lw      $s1,SRG_ARG_LENGTH($zero)
    lw      $s2,SRG_ARG_TARGET($zero)
    addiu   $t0,$s0,-32
    ori     $t1,$zero,SRG_PRIMER_LOCAL
    ori     $t2,$zero,15
    mtc0    $t1,$0
    mtc0    $t0,$1
    mtc0    $t2,$2
    move    $t1,$zero
    move    $t3,$zero
    .rept 56
    nop
    .endr
accu_srg_setup:
    /* Patched with MEM_ADDR, DRAM_ADDR, RD_LEN and the selected observer. */
    .rept 112
    nop
    .endr
accu_srg_late:
    sw      $t1,SRG_RESULT($zero)
    sw      $t3,SRG_POLLS($zero)
accu_srg_break:
    break   0
     nop
accu_srg_rsp_end:
    .set pop
