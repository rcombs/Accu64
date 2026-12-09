#include "kseg1_dwell.h"
#include "kseg1_load.inc"

    .set noreorder
    .section .text.accu_kseg1_dwell_sample,"ax",@progbits
    .balign 32
    .globl accu_kseg1_dwell_prime
    .ent accu_kseg1_dwell_prime
accu_kseg1_dwell_prime:
    /* Warm the prime and Count-only wait before making the data access. */
    la      $t0,.Lprime
    la      $t1,.Lprime_end
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop
    sync
    b       .Lprime
     nop

    .balign 32
.Lprime:
    mfc0    $t0,$9
    lw      $t1,0($a0)
    xori    $t1,$t1,0
    mfc0    $t2,$9
    addu    $t3,$t2,$a1
    /* Bound progress independently of Count as well as by the deadline.
       The loop takes more than one CPU Count per iteration. */
    move    $t4,$a1
1:  mfc0    $t5,$9
    subu    $t5,$t5,$t3
    bgez    $t5,2f
     addiu  $t4,$t4,-1
    bnez    $t4,1b
     nop
2:  sw      $t0,DWELL_PRIME_START($a2)
    sw      $t2,DWELL_PRIME_END($a2)
    sw      $t1,DWELL_PRIME_VALUE($a2)
    jr      $ra
     nop
    .balign 32
.Lprime_end:
    .end accu_kseg1_dwell_prime

    .globl accu_kseg1_dwell_warm
    .ent accu_kseg1_dwell_warm
accu_kseg1_dwell_warm:
    la      $t0,accu_kseg1_dwell_sample
    cache   0x14,0($t0)
    cache   0x14,32($t0)
    sync
    jr      $ra
     nop
    .end accu_kseg1_dwell_warm

    .balign 32
    .globl accu_kseg1_dwell_sample
    .ent accu_kseg1_dwell_sample
accu_kseg1_dwell_sample:
    /* Adjacent pre-opening Count is outside the four original words. */
    mfc0    $t9,$9
    kseg1_dependent_load
    sw      $t9,DWELL_ADJACENT($a1)
    sw      $t0,DWELL_LOAD_START($a1)
    sw      $v1,DWELL_LOAD_END($a1)
    sw      $t1,DWELL_VALUE($a1)
    jr      $ra
     sw     $t2,DWELL_CONSUMED($a1)
    .end accu_kseg1_dwell_sample
