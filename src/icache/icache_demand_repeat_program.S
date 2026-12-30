#include "icache_demand_repeat_layout.h"
#include "icache_pair_body.inc"

/* The source-attribution arms deliberately write the original trace. */
#if defined(IDR_SINGLE_PROFILE) && !defined(IDR_SOURCE_PROFILE)
#define IDR_DEFER_TRACE
#endif

#ifdef IDR_GUARDED_PROFILE
#include "cpu/count_phase_gate.inc"
#endif

    .set push
    .set noreorder
    .set nomacro
#ifdef IDR_ARRIVAL_PROFILE
    .section .rodata.accu64.after_scopes.final.109.icache_arrival_line,"a",@progbits
#elif defined(IDR_SOURCE_PROFILE)
    .section .rodata.accu64.after_scopes.final.109.icache_source_line,"a",@progbits
#elif defined(IDR_BANK_PROFILE)
    .section .rodata.accu64.after_scopes.final.108.icache_dirty_line,"a",@progbits
#elif defined(IDR_REFRESH_PROFILE)
    .section .rodata.accu64.after_scopes.final.107.icache_refresh_line,"a",@progbits
#elif defined(IDR_COMPARE_PROFILE)
    .section .rodata.accu64.after_scopes.final.106.icache_compare_line,"a",@progbits
#elif defined(IDR_SINGLE_PROFILE)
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
#ifdef IDR_SOURCE_PROFILE
    lui   $k1,0xa470
    lw    $k0,28($k1)
#endif
#ifdef IDR_LOCALITY_PROFILE
#ifdef IDR_DEFER_TRACE
    addiu $sp,$sp,-96
#endif
#if defined(IDR_REFRESH_PROFILE) || defined(IDR_SOURCE_PROFILE)
#ifndef IDR_DEFER_TRACE
    addiu $sp,$sp,-64
#endif
    sd    $s4,32($sp)
    sd    $s5,40($sp)
    sd    $s6,48($sp)
#ifdef IDR_SOURCE_PROFILE
    or    $s4,$k0,$zero
    lw    $s6,ICL_TAG_B($a3)
#else
    lw    $s4,ICL_TAG_A($a3)
    lw    $s5,ICL_REFRESH_SELECT($s4)
#endif
#elif defined(IDR_GUARDED_PROFILE) || (defined(IDR_SINGLE_PROFILE) && !defined(IDR_DEFER_TRACE))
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
#ifdef IDR_DEFER_TRACE
    bal   .Ltrace_save
     sd   $s2,16($sp)
#else
    bal   1f
     nop
#endif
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
#ifdef IDR_COMPARE_PROFILE
    b     .Lcompare_beam
     nop
#endif
#else
    beqz  $t0,.Lfailure
     lui  $t8,0xa440
#endif
#ifndef IDR_COMPARE_PROFILE
#ifdef IDR_CLOSED_LINE_DEFAULT
    /* Select the compare poll before observing the immediate edge. */
    or    $v0,$zero,$zero
    or    $v1,$zero,$zero
    beqz  $s0,.Lclosed_line_edge
     andi $t6,$a2,0xff
#endif
    mfc0  $t1,$9
    lw    $t4,16($t8)
    mfc0  $t3,$9
    or    $t7,$t4,$zero
    or    $t6,$t1,$zero
#ifdef IDR_CLOSED_LINE_DEFAULT
    lui   $t5,0x0020
#else
    andi  $t0,$a2,0x100
    beqz  $t0,.Lgate
     lui  $t5,0x0020
#endif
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
#ifdef IDR_ROW_PRIME_PROFILE
    beqz  $t0,.Lprime_rows
#else
    beqz  $t0,.Lgate
#endif
     subu $t2,$t3,$t5
    bgez  $t2,.Lfailure
     or   $t7,$t4,$zero
    b     .Lbeam
     or   $t6,$t1,$zero
#endif

.Lgate:
    or    $t1,$t6,$zero
#ifdef IDR_LOCALITY_PROFILE
    addu  $t5,$t3,$s0
#ifdef IDR_ARRIVAL_PROFILE
    addiu $t5,$t5,-3
#endif
#ifdef IDR_GUARDED_PROFILE
    addiu $t5,$t5,-ICL_NEAR_GATE_LEAD
#endif
#else
    addiu $t5,$t3,IDR_LAUNCH
#endif
#ifdef IDR_CLOSED_LINE_DEFAULT
    andi  $t6,$a2,0xff
#else
    or    $v0,$zero,$zero
    or    $v1,$zero,$zero
    andi  $t6,$a2,0xff
#endif
#ifdef IDR_ARRIVAL_PROFILE
    srl   $t2,$a2,13
    sll   $t2,$t2,2
    bal   19f
     nop
19: addiu $ra,$ra,.Lirq_launch-19b
    subu  $ra,$ra,$t2
#endif
3:  mfc0  $t0,$9
    subu  $t2,$t0,$t5
    bltz  $t2,3b
     nop
#ifdef IDR_ARRIVAL_PROFILE
    jr    $ra
     mfc0 $s0,$9
    .org idr_runner + 0x100 - 4 * (ICL_IRQ_FIRST + 5)
    .rept 5
    nop
    .endr
    .org idr_runner + 0x100 - 4 * ICL_IRQ_FIRST
.Lirq_launch:
    /* Re-arm well before the interval. Read IP2 on consecutive clocks
       before OPEN without changing the phase stamps or refill body. */
    .set noat
    mfc0  $s4,$13
    mfc0  $s5,$13
    mfc0  $s6,$13
    mfc0  $gp,$13
    mfc0  $k0,$13
    mfc0  $k1,$13
    mfc0  $at,$13
    .set at
    nop
    nop
    mfc0  $s2,$9
    mfc0  $a2,$9
    nop
#else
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
#ifdef IDR_COMPARE_PROFILE
    /* The compare wait lives out of line. Preserve the original
       single-refill half-stamp distance from OPEN. */
    .org idr_runner + 0x100 - 20
#endif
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
#ifdef IDR_ARRIVAL_PROFILE
    accu_icache_pair idr_open,idr_pair,idr_close,1
#else
    accu_icache_pair idr_open,idr_pair,idr_close
#endif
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
#ifdef IDR_REFRESH_PROFILE
    b     .Lrefresh_restore
     nop
.Lrefresh_closed:
#endif
#ifdef IDR_ARRIVAL_PROFILE
    b     .Lirq_trace
     lw   $t8,ICL_TAG_B($a3)
.Lirq_traced:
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
#ifdef IDR_GUARDED_PROFILE
    sw    $k0,ICL_PRE_TAG_A($a3)
    sw    $k1,ICL_PRE_TAG_B($a3)
#endif
#ifdef IDR_DEFER_TRACE
    sw    $s7,ICL_PRE_TAG_A($a3)
    sw    $fp,ICL_PRE_TAG_B($a3)
#endif
#ifdef IDR_SOURCE_PROFILE
    sw    $s4,0($s6)
    sw    $s5,4($s6)
    sw    $k1,8($s6)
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
#if defined(IDR_REFRESH_PROFILE) || defined(IDR_SOURCE_PROFILE) || defined(IDR_ARRIVAL_PROFILE)
    ld    $s4,32($sp)
    ld    $s5,40($sp)
    ld    $s6,48($sp)
#endif
#ifdef IDR_DEFER_TRACE
    ld    $s7,56($sp)
    ld    $fp,64($sp)
#if defined(IDR_REFRESH_PROFILE) || defined(IDR_ARRIVAL_PROFILE)
    ld    $gp,72($sp)
#endif
    jr    $t9
     addiu $sp,$sp,96
#elif defined(IDR_SOURCE_PROFILE)
    jr    $t9
     addiu $sp,$sp,64
#else
    jr    $t9
     addiu $sp,$sp,32
#endif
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
#ifdef IDR_CLOSED_LINE_DEFAULT
.Lclosed_line_edge:
    /* No RCP read is needed from the last low Cause tap to the offer. */
    mfc0  $t2,$13
    andi  $t2,$t2,0x400
    bnez  $t2,.Lfailure
     mfc0 $t1,$9
    mfc0  $t5,$9
    /* Include the gap from the last witness in the preceding phase. */
    addiu $t5,$t5,32767
    or    $t4,$s1,$zero
    addiu $t7,$s1,-2
21: mfc0  $t0,$9
    mfc0  $t2,$13
    mfc0  $t3,$9
    andi  $t2,$t2,0x400
    bnez  $t2,22f
     subu $t2,$t3,$t5
    bltz  $t2,21b
     or   $t1,$t0,$zero
    b     .Lfailure
     nop
22: or    $s0,$t3,$zero
    .rept 2 * ICL_POST_COMPARE_DELAY
    nop
    .endr
    b     idr_open
     or   $a2,$t3,$zero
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
    or    $k0,$zero,$zero
    or    $k1,$zero,$zero
    b     .Lguard_open_lead
     nop
    .set at
#endif
#ifdef IDR_SINGLE_PROFILE
    .org idr_runner + 0x200
.Lsingle_prime:
    /* Both helper calls have finished. Install A on the shared index or
       invalidate the selected disjoint indices before acquiring the beam. */
#ifdef IDR_DEFER_TRACE
    beqz  $t0,.Lfailure
     nop
#else
    sd    $s2,16($sp)
    beqz  $t0,.Lfailure
     sd   $s3,24($sp)
#endif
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
#ifdef IDR_SOURCE_PROFILE
    lui   $k0,0xa470
    lw    $s5,28($k0)
#endif
    mfc0  $t5,$28
    cache 0x04,0($a0)
    nop
    nop
#ifdef IDR_DEFER_TRACE
    /* A cached trace store can evict a dirty victim into either helper
       bank. Keep the initial tags in registers through the close. */
    mfc0  $s7,$28
    cache 0x04,0($a1)
    nop
    nop
    mfc0  $fp,$28
    mtc0  $t5,$28
    b     .Lsingle_ready
     nop
#else
    mfc0  $t6,$28
    cache 0x04,0($a1)
    sw    $t6,ICL_PRE_TAG_A($a3)
    nop
    mfc0  $t6,$28
    mtc0  $t5,$28
    b     .Lsingle_ready
     sw   $t6,ICL_PRE_TAG_B($a3)
#endif
#endif
#ifdef IDR_COMPARE_PROFILE
.Lcompare_beam:
    /* VI is the only enabled MI source. Count brackets the last low and
       first high Cause reads. Nothing on this path requests the RCP bus. */
    mfc0  $t5,$9
    addiu $t5,$t5,8192
    or    $t6,$t5,$zero
7:  mfc0  $t1,$9
    mfc0  $t0,$13
    mfc0  $t3,$9
    andi  $t0,$t0,0x400
    bnez  $t0,8f
     subu $t2,$t3,$t5
    bgez  $t2,.Lfailure
     or   $t6,$t1,$zero
    b     7b
     nop
8:  or    $t4,$s1,$zero
#ifdef IDR_REFRESH_PROFILE
    b     .Lrefresh_gate
#elif defined(IDR_SOURCE_PROFILE)
    b     .Lsource_status
#elif defined(IDR_ROW_PRIME_PROFILE)
    b     .Lprime_rows
#else
    b     .Lgate
#endif
     addiu $t7,$s1,-2
#endif
#ifdef IDR_ROW_PRIME_PROFILE
.Lprime_rows:
    /* Start late enough that the last setup access is a read from each
       helper's own DRAM page. KSEG1 leaves the prepared I-tags intact. */
#ifdef IDR_ARRIVAL_PROFILE
    addiu $t2,$s1,2
    sw    $t2,12($t8)
    sw    $zero,16($t8)
    sync
#endif
    addu  $t2,$t3,$s0
    addiu $t2,$t2,-256
16: mfc0  $v0,$9
    subu  $v0,$v0,$t2
    bltz  $v0,16b
     lui  $t0,0x2000
#ifdef IDR_ARRIVAL_PROFILE
    b     .Ldirect_refresh
     lui  $t0,0xa470
.Ldirect_prime:
#endif
    or    $v0,$t0,$a0
    lw    $v0,0($v0)
    or    $v0,$v0,$zero
    or    $v1,$t0,$a1
    lw    $v1,0($v1)
    b     .Lgate
     or   $v1,$v1,$zero
#endif
#ifdef IDR_SOURCE_PROFILE
.Lsource_status:
    addu  $t2,$t3,$s0
    addiu $t2,$t2,-96
15: mfc0  $v0,$9
    subu  $v0,$v0,$t2
    bltz  $v0,15b
     lui  $t0,0xa470
    lw    $k1,28($t0)
    b     .Lgate
     or   $k1,$k1,$zero
#endif
#ifdef IDR_REFRESH_PROFILE
.Lrefresh_gate:
    addu  $t2,$t3,$s0
    addiu $t2,$t2,-ICL_REFRESH_LEAD
    lui   $t0,0xa470
    lui   $k0,2
9:  mfc0  $v0,$9
    subu  $v0,$v0,$t2
    bltz  $v0,9b
     nop
    lw    $v1,16($t0)
    and   $v0,$v1,$k0
    beqz  $v0,.Lfailure
     nop
    mfc0  $s6,$9
    or    $gp,$v1,$zero
    nop
    andi  $v0,$s5,3
    beqz  $v0,10f
     addiu $v0,$v0,-2
    bnez  $v0,11f
     nop
    xor   $v1,$v1,$k0
11: sw    $v1,16($t0)
10: sync
    lw    $k0,16($t0)
    /* The primer changes the DRAM row without filling the I-cache. */
    addu  $t2,$t3,$s0
    addiu $t2,$t2,-160
13: mfc0  $v0,$9
    subu  $v0,$v0,$t2
    bltz  $v0,13b
     andi $v1,$s5,12
#ifdef IDR_BANK_PROFILE
    beqz  $v1,.Lbank_status
#else
    beqz  $v1,.Lgate
#endif
     or   $k1,$zero,$zero
    lui   $t0,0x2000
    or    $t0,$t0,$a1
    addiu $v1,$v1,-4
    sll   $v1,$v1,9
    addu  $t0,$t0,$v1
    lw    $k1,0($t0)
    or    $k1,$k1,$zero
#ifdef IDR_BANK_PROFILE
    andi  $v1,$s5,ICL_DIRTY_NEXT
    beqz  $v1,.Lbank_status
     nop
    /* A same-value store dirties the page. The dependent return from
       the reread precedes the independent BANK_STATUS observation. */
    sw    $k1,0($t0)
    lw    $k1,0($t0)
    or    $k1,$k1,$zero
.Lbank_status:
    addu  $t2,$t3,$s0
    addiu $t2,$t2,-96
14: mfc0  $v0,$9
    subu  $v0,$v0,$t2
    bltz  $v0,14b
     lui  $t0,0xa470
    lw    $k1,28($t0)
    b     .Lgate
     or   $k1,$k1,$zero
#else
    andi  $v1,$s5,0x30
    beqz  $v1,.Lgate
     nop
    /* Keep B's bank prepared by the first primer. Change only the
       last serving bank or device with a second dependent read. */
    addu  $t2,$t3,$s0
    addiu $t2,$t2,-96
14: mfc0  $v0,$9
    subu  $v0,$v0,$t2
    bltz  $v0,14b
     sll  $t0,$v1,16
    lui   $v1,0x2000
    or    $v1,$v1,$a1
    xor   $t0,$v1,$t0
    lw    $v1,0($t0)
    b     .Lgate
     or   $v1,$v1,$zero
#endif

.Lrefresh_restore:
    /* All scored timestamps and the post-loop beam sample precede
       this access. Restore refresh before publishing the trace. */
    lui   $t8,0xa470
    lw    $s1,16($t8)
    lui   $s5,2
    or    $s5,$s5,$s1
    mfc0  $ra,$9
    beq   $s1,$s5,12f
     nop
    sw    $s5,16($t8)
12: sync
    lw    $s5,16($t8)
    sw    $k1,ICL_REFRESH_PRIME_WORD($s4)
    sw    $s6,ICL_REFRESH_OPEN($s4)
    sw    $gp,ICL_REFRESH_BEFORE($s4)
    sw    $k0,ICL_REFRESH_INSIDE($s4)
    sw    $ra,ICL_REFRESH_CLOSE($s4)
    sw    $s1,ICL_REFRESH_LAST($s4)
    b     .Lrefresh_closed
     sw   $s5,ICL_REFRESH_RESTORED($s4)
#endif
#ifdef IDR_ARRIVAL_PROFILE
.Ldirect_refresh:
    lw    $s1,16($t0)
    andi  $v1,$a2,ICL_IRQ_PAUSE
    beqz  $v1,17f
     lui  $v0,2
    xor   $v0,$v0,$s1
    sw    $v0,16($t0)
17: sync
    lw    $v0,16($t0)
    lw    $v1,ICL_TAG_B($a3)
    sw    $s1,28($v1)
    sw    $v0,32($v1)
    mfc0  $v0,$9
    sw    $v0,40($v1)
    /* The RI intervention and its witnesses precede both row-prime reads. */
    b     .Ldirect_prime
     lui  $t0,0x2000

.Lirq_trace:
    .set noat
    /* The post-close beam stamp precedes these RI accesses. */
    sw    $s1,52($t8)
    sw    $ra,56($t8)
#ifdef IDR_FILL_ARRIVAL_PROFILE
    dsrl32 $s1,$v1,0
    sw    $s1,60($t8)
    dsrl32 $s1,$v0,0
    sw    $s1,64($t8)
#endif
    or    $s1,$t8,$zero
    sw    $at,24($s1)
    lui   $t8,0xa470
    lw    $ra,16($t8)
    lui   $at,2
    or    $at,$ra,$at
    beq   $at,$ra,18f
     sw   $ra,36($s1)
    sw    $at,16($t8)
18: sync
    lw    $ra,16($t8)
    sw    $ra,44($s1)
    mfc0  $ra,$9
    sw    $ra,48($s1)
    sw    $s4,0($s1)
    sw    $s5,4($s1)
    sw    $s6,8($s1)
    sw    $gp,12($s1)
    sw    $k0,16($s1)
    b     .Lirq_traced
     sw   $k1,20($s1)
    .set at
#endif
#ifdef IDR_DEFER_TRACE
.Ltrace_save:
    sd    $s7,56($sp)
    sd    $fp,64($sp)
#if defined(IDR_REFRESH_PROFILE) || defined(IDR_ARRIVAL_PROFILE)
    sd    $gp,72($sp)
#endif
#ifdef IDR_ARRIVAL_PROFILE
    sd    $s4,32($sp)
    sd    $s5,40($sp)
    sd    $s6,48($sp)
#endif
    jr    $ra
     sd   $s3,24($sp)
#endif
    .org idr_runner + IDR_RUNNER_BYTES
    .set pop
