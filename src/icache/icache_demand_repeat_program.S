#include "icache_demand_repeat_layout.h"

#ifdef IDR_GUARDED_PROFILE
#include "cpu/count_phase_gate.inc"
#endif

    .set push
    .set noreorder
    .set nomacro
#ifdef IDR_SINGLE_PROFILE
    .section .rodata.accu64.after_scopes.final.105.icache_single_miss,"a",@progbits
#elif defined(IDR_GUARDED_PROFILE)
    .section .rodata.accu64.after_scopes.final.104.icache_near_line,"a",@progbits
#elif defined(IDR_CLOSED_PROFILE)
    .section .rodata.accu64.after_scopes.final.102.icache_closed_line,"a",@progbits
#elif defined(IDR_LOCALITY_PROFILE)
    .section .rodata.accu64.after_scopes.final.101.icache_demand_locality,"a",@progbits
#else
    .section .rodata.accu64.after_scopes.final.98.icache_demand_repeat,"a",@progbits

    /* The second line is harmless even if fetched speculatively.
       Only the first line contains instructions on the helper's path. */
    .macro helper name,target,entry
    .balign IDR_LINE
    .globl \name
\name:
    .org \name + \entry
    jr    $ra
     addiu \target,\target,1
    .org \name + IDR_HELPER_BYTES
    .endm

    helper idr_a0,$v0,0
    helper idr_a8,$v0,8
    helper idr_a24,$v0,24
    helper idr_b0,$v1,0
    helper idr_b8,$v1,8
    helper idr_b24,$v1,24
#endif

    .balign IDR_LINE
    .globl idr_runner, idr_open, idr_pair, idr_close
idr_runner:
    /* a0/a1 are cached helper PCs. The low 8 bits of a2 hold pairs,
       bit 8 selects a live beam. a3 is the output. */
    or    $t9,$ra,$zero
#ifdef IDR_LOCALITY_PROFILE
#if defined(IDR_GUARDED_PROFILE) || defined(IDR_SINGLE_PROFILE)
    addiu $sp,$sp,-32
#endif
#ifdef IDR_GUARDED_PROFILE
    sd    $s2,16($sp)
    sd    $s3,24($sp)
    lw    $s2,ICL_TAG_A($a3)   /* Requested opening phase. */
    lw    $s3,ICL_TAG_B($a3)   /* Guarded DPC Count reference. */
#elif !defined(IDR_SINGLE_PROFILE)
    addiu $sp,$sp,-16
#endif
    sd    $s0,0($sp)
    sd    $s1,8($sp)
    lw    $s0,IDL_AGE($a3)
    lw    $s1,IDL_PRIME_ADDR($a3)
#endif
    bal   1f
     nop
1:  addiu $t0,$ra,idr_runner-1b
    addiu $t1,$t0,IDR_RUNNER_BYTES
2:  cache 0x14,0($t0)
    addiu $t0,$t0,IDR_LINE
    bne   $t0,$t1,2b
     nop
    sync
    /* Leave B resident, with both helpers resident on disjoint visits. */
    jalr  $a0
     or   $v0,$zero,$zero
    jalr  $a1
     or   $v1,$zero,$zero
    and   $t0,$v0,$v1
#ifdef IDR_SINGLE_PROFILE
    b     .Lsingle_prime
     lui  $t8,0xa440
.Lsingle_ready:
#else
    beqz  $t0,.Lfailure
     lui  $t8,0xa440
#endif
    mfc0  $t1,$9
    lw    $t4,16($t8)
    mfc0  $t3,$9
    or    $t7,$t4,$zero
    or    $t6,$t1,$zero
    andi  $t0,$a2,0x100
    beqz  $t0,.Lgate
     lui  $t5,0x0020
    addu  $t5,$t5,$t3
.Lbeam:
    mfc0  $t1,$9
    lw    $t4,16($t8)
    mfc0  $t3,$9
#ifdef IDR_CLOSED_PROFILE
    addiu $t0,$s1,-2
    xor   $t0,$t7,$t0
    xor   $t2,$t4,$s1
#else
    xori  $t0,$t7,IDR_BEAM-2
    xori  $t2,$t4,IDR_BEAM
#endif
    or    $t0,$t0,$t2
    beqz  $t0,.Lgate
     subu $t2,$t3,$t5
    bgez  $t2,.Lfailure
     or   $t7,$t4,$zero
    b     .Lbeam
     or   $t6,$t1,$zero

.Lgate:
    or    $t1,$t6,$zero
#ifdef IDR_LOCALITY_PROFILE
    addu  $t5,$t3,$s0
#ifdef IDR_GUARDED_PROFILE
    addiu $t5,$t5,-ICL_NEAR_GATE_LEAD
#endif
#else
    addiu $t5,$t3,IDR_LAUNCH
#endif
    or    $v0,$zero,$zero
    or    $v1,$zero,$zero
    andi  $t6,$a2,0xff
3:  mfc0  $t0,$9
    subu  $t2,$t0,$t5
    bltz  $t2,3b
     nop
#ifdef IDR_LOCALITY_PROFILE
#ifdef IDR_GUARDED_PROFILE
    mfc0  $s0,$9
    b     .Lphase_guard
     mfc0 $a2,$9
#else
    /* Prime and sham paths have the same issue slots. The independent
       gate precedes the prime. The demand opens at a fixed instruction
       distance from the dependent use of the returned data. */
#ifdef IDR_CLOSED_PROFILE
    or    $s1,$zero,$zero
#endif
    beqz  $s1,.Lsham
     mfc0 $s0,$9
    lw    $s1,0($s1)
    b     .Lprimed
     or   $s1,$s1,$zero
.Lsham:
    or    $s1,$zero,$zero
    b     .Lprimed
#ifdef IDR_SINGLE_PROFILE
     mfc0 $s2,$9             /* Replace the sham delay-slot NOP at OPEN - 12. */
#else
     or   $s1,$s1,$zero
#endif
.Lprimed:
    mfc0  $a2,$9
#endif
#endif
#ifdef IDR_GUARDED_PROFILE
    /* Retain an independent half-Count witness without changing the
       timed body or any of its instruction PCs. VR4300 UM §6.3.3. */
    .org idr_runner + 0x100 - 12
.Lguard_open_lead:
    mfc0  $s2,$9
    nop
    nop
#endif
#ifdef IDR_CLOSED_PROFILE
    /* Keep the measured IDL1 body at its original scratch PC. */
    .org idr_runner + 0x100
#endif
    .balign IDR_LINE
idr_open:
    mfc0  $t0,$9
    nop
    nop
idr_pair:
    jalr  $a0
     nop
    jalr  $a1
     nop
    addiu $t6,$t6,-1
    bnez  $t6,idr_pair
     nop
idr_close:
    mfc0  $t2,$9
    nop
    nop
#ifdef IDR_CLOSED_PROFILE
#if defined(IDR_GUARDED_PROFILE) || defined(IDR_SINGLE_PROFILE)
    mfc0  $s3,$9
#endif
    lw    $t5,16($t8)
    mfc0  $t6,$9
#else
    lw    $a0,16($t8)
    mfc0  $a1,$9
#endif
    nop
    nop
    sw    $t7,IDR_PREVIOUS($a3)
    sw    $t1,IDR_BEAM_LO($a3)
    sw    $t3,IDR_BEAM_HI($a3)
    sw    $t4,IDR_BEAM_VALUE($a3)
    sw    $t0,IDR_OPEN($a3)
    sw    $t2,IDR_CLOSE($a3)
#ifdef IDR_CLOSED_PROFILE
    sw    $t5,IDR_AFTER($a3)
    sw    $t6,IDR_AFTER_COUNT($a3)
    /* VR4300 manual §5.4.8. Observe both final tags without touching
       either helper, and return the caller's TagLo. */
    mfc0  $t5,$28
    cache 0x04,0($a0)
    nop
    nop
    mfc0  $t6,$28
    cache 0x04,0($a1)
    sw    $t6,ICL_TAG_A($a3)
    nop
    mfc0  $t6,$28
    mtc0  $t5,$28
    sw    $t6,ICL_TAG_B($a3)
#else
    sw    $a0,IDR_AFTER($a3)
    sw    $a1,IDR_AFTER_COUNT($a3)
#endif
    sw    $v0,IDR_RETURN_A($a3)
    sw    $v1,IDR_RETURN_B($a3)
#ifdef IDR_LOCALITY_PROFILE
    sw    $s0,IDL_PRIME_OPEN($a3)
    sw    $a2,IDL_PRIME_CLOSE($a3)
#if defined(IDR_GUARDED_PROFILE) || defined(IDR_SINGLE_PROFILE)
    sw    $s2,ICL_PRE_OPEN($a3)
    sw    $s3,ICL_POST_CLOSE($a3)
#endif
#ifndef IDR_CLOSED_PROFILE
    sw    $s1,IDL_PRIME_WORD($a3)
#endif
    b     .Ldone
     or   $v0,$zero,$zero
.Lfailure:
    addiu $v0,$zero,1
.Ldone:
    ld    $s0,0($sp)
    ld    $s1,8($sp)
#if defined(IDR_GUARDED_PROFILE) || defined(IDR_SINGLE_PROFILE)
    ld    $s2,16($sp)
    ld    $s3,24($sp)
    jr    $t9
     addiu $sp,$sp,32
#else
    jr    $t9
     addiu $sp,$sp,16
#endif
#else
    jr    $t9
     or   $v0,$zero,$zero
.Lfailure:
    jr    $t9
     addiu $v0,$zero,1
#endif
#ifdef IDR_GUARDED_PROFILE
    .org idr_runner + 0x200
.Lphase_guard:
    /* Every line in this path was filled before the helpers were
       warmed. Keep all live state in registers through the close. */
    .set noat
    or    $t5,$a3,$zero
    or    $a3,$s2,$zero
    or    $s2,$t9,$zero
    or    $at,$t6,$zero
    or    $v0,$t3,$zero
    bal   9f
     or   $v1,$t7,$zero
9:  addiu $t9,$ra,.Lphase_sled-9b
    accu_count_phase_jump $s3
    .rept 5
    nop
    .endr
.Lphase_sled:
    b     .Lphase_restore
     or   $t9,$s2,$zero
.Lphase_restore:
    /* Include the restore and stamp path in the six-clock gate.
       The independent pre-OPEN stamp checks the resulting phase. */
    or    $t3,$v0,$zero
    or    $t7,$v1,$zero
    or    $t4,$s1,$zero
    or    $t6,$at,$zero
    or    $a3,$t5,$zero
    or    $v0,$zero,$zero
    or    $v1,$zero,$zero
    nop
    nop
    b     .Lguard_open_lead
     nop
    .set at
#endif
#ifdef IDR_SINGLE_PROFILE
    .org idr_runner + 0x200
.Lsingle_prime:
    /* Both helper calls have finished. Install A on the shared index or
       invalidate the selected disjoint indices before acquiring the beam. */
    sd    $s2,16($sp)
    beqz  $t0,.Lfailure
     sd   $s3,24($sp)
    andi  $t0,$a2,ICL_PRIME_ALIAS_A
    beqz  $t0,4f
     andi $t0,$a2,ICL_DROP_A
    cache 0x14,0($a0)
4:  beqz  $t0,5f
     andi $t0,$a2,ICL_DROP_B
    cache 0x00,0($a0)
5:  beqz  $t0,6f
     nop
    cache 0x00,0($a1)
6:  sync
    mfc0  $t5,$28
    cache 0x04,0($a0)
    nop
    nop
    mfc0  $t6,$28
    cache 0x04,0($a1)
    sw    $t6,ICL_PRE_TAG_A($a3)
    nop
    mfc0  $t6,$28
    mtc0  $t5,$28
    b     .Lsingle_ready
     sw   $t6,ICL_PRE_TAG_B($a3)
#endif
    .org idr_runner + IDR_RUNNER_BYTES - IDR_LINE
    .org idr_runner + IDR_RUNNER_BYTES
    .set pop
