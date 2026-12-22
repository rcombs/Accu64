#define ACCU64_REFILL_VICTIMS
#define stage_refill_evictions accu_sp_cache_refill_victims_stage_refill_evictions
#define stage_refill_evictions_relative accu_sp_cache_refill_victims_stage_refill_evictions_relative
#define stage_refill_aperture accu_sp_cache_refill_victims_stage_refill_aperture
#define refill_program accu_sp_cache_refill_victims_refill_program
#define refill_program_end accu_sp_cache_refill_victims_refill_program_end
#define refill_program_offer accu_sp_cache_refill_victims_refill_program_offer
#include "sp_cache_refill_work.inc"
#include "sp_read_victims_refresh_program.inc"
#include "sp_inpage_read_visibility_program.inc"

    /* Copied to a fixed, prewarmed CPU address for the single-victim scope.
       a0 is the access address, a1 the uncached record, a2 the deadline. */
    .section .rodata.accu64.after_scopes.single_victim,"a",@progbits
    .balign 32
    .globl accu_sp_single_victim, accu_sp_single_victim_access, accu_sp_single_victim_end
accu_sp_single_victim:
    lui     $t0,0xa404
    ori     $t1,$zero,0x12d
    mfc0    $t8,$9
    sw      $t1,16($t0)
    sync
    mfc0    $t9,$9
1:
    mfc0    $t0,$9
    subu    $t0,$t0,$t9
    sltu    $t0,$t0,$a2
    bnez    $t0,1b
     nop
    mfc0    $t6,$9
    mfc0    $v0,$13
    mfc0    $t2,$9
accu_sp_single_victim_access:
    lw      $t4,0($a0)
    or      $t4,$t4,$zero
    mfc0    $t3,$9
    mfc0    $v1,$13
    mfc0    $t5,$9

    andi    $t0,$v0,0x400
    bnez    $t0,4f
     andi   $t0,$v1,0x400
    bnez    $t0,5f
     move   $t7,$t3
2:
    mfc0    $t1,$9
    mfc0    $t0,$13
    andi    $t0,$t0,0x400
    bnez    $t0,6f
     subu   $a3,$t1,$t9
    sltiu   $a3,$a3,4096
    bnez    $a3,2b
     move   $t7,$t1
    b       7f
     move   $t1,$zero
4:
    move    $t7,$t8
    b       7f
     move   $t1,$t2
5:
    move    $t7,$t6
    b       7f
     move   $t1,$t5
6:
    mfc0    $t1,$9
7:
    sw      $t8,0($a1)
    sw      $t9,4($a1)
    sw      $t2,8($a1)
    sw      $t3,12($a1)
    sw      $t4,16($a1)
    sw      $v0,20($a1)
    sw      $v1,24($a1)
    sw      $t7,28($a1)
    jr      $ra
     sw     $t1,32($a1)
    .balign 32
accu_sp_single_victim_end:
