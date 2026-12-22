#include "../../tests/dcache_zero_phase/layout.h"
#ifdef ZERO_FIRST_STORE_COMPARE
#include "rdram_fixtures.h"
#endif

    .set noreorder
    .text
    .balign 32
    .globl zero_phase_work
    .ent zero_phase_work
zero_phase_work:
    /* Target, alias, uncached sample, initial state: warm/clean/dirty. */
#if defined(ZERO_CROSSING) || defined(ZERO_FIRST_STORE_COMPARE_TIGHT)
    addiu   $sp,$sp,-64
    sd      $s6,48($sp)
    sd      $s7,56($sp)
#else
    addiu   $sp,$sp,-48
#endif
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)

    move    $s0,$a0
    move    $s1,$a2
    lui     $s2,0xa440
    lw      $s3,DELAY($s1)

    /* Warm the full launch and store instruction sequence before staging
     * data. The 64 data indices are the same in every state. */
#ifdef ZERO_FIRST_STORE_COMPARE
    li      $t0,ACCU_SCRATCH_BASE+OHC_CODE_OFFSET
    addiu   $t1,$t0,.Lwarm_end-zero_phase_work
    addiu   $t0,$t0,.Llaunch-zero_phase_work
#else
    la      $t0,.Llaunch
    la      $t1,.Lwarm_end
#endif
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop

    bnez    $a3,.Lresident
     nop
    move    $a1,$a0
.Lresident:
    move    $t0,$a1
    addiu   $t1,$a1,WINDOW_BYTES
.Linvalidate:
    cache   0x01,0($t0)
    addiu   $t0,$t0,LINE_BYTES
    bne     $t0,$t1,.Linvalidate
     nop
    sync

    move    $t0,$a1
    li      $t2,VICTIM_TAG
.Lprepare:
    sw      $t2,0($t0)
    addiu   $t0,$t0,LINE_BYTES
    bne     $t0,$t1,.Lprepare
     nop
    xori    $t2,$a3,2
    beqz    $t2,.Lprepared
     move   $t0,$a1
.Lclean:
    cache   0x19,0($t0)
    addiu   $t0,$t0,LINE_BYTES
    bne     $t0,$t1,.Lclean
     nop
.Lprepared:
    sync
    lui     $t0,0x2000
    addu    $t0,$a1,$t0
    lw      $t1,0($t0)
    lw      $t2,WINDOW_BYTES-LINE_BYTES($t0)
    sw      $t1,ALIAS_START($s1)
    sw      $t2,ALIAS_END($s1)

#ifdef ZERO_FIRST_STORE
    /* Reuse the launch alignment padding for the sampled halfline.
     * The older profiles supply HALF_LINE and retain the same SW PC. */
    srl     $a2,$s3,16
#ifdef ZERO_FIRST_STORE_COMPARE_TIGHT
    srl     $s6,$s3,31
    andi    $a2,$a2,0x3fe
#endif
    andi    $s3,$s3,0xffff
    addiu   $a3,$a2,-2
#ifdef ZERO_FIRST_STORE_COMPARE_TIGHT
    beqz    $s6,1f
     nop
    addiu   $a3,$a3,-2
1:
#endif
#endif
#ifdef ZERO_CROSSING
    lui     $s6,0xa470
    la      $s7,zero_cross_saved_refresh
    lui     $t0,0x2000
    or      $s7,$s7,$t0
    lw      $t0,BEAM_PROBE($s1)
    la      $a3,.Lbulk
    beqz    $t0,.Llaunch
     nop
    la      $a3,.Lprobe
#endif
#include "dcache_zero_phase_launch.inc"
#ifdef ZERO_CROSSING
    /* Arm the exception recovery word before touching the gate.
     * As in the opcode crossing test, settle and sample RI before
     * the timed body and restore it before backing reads. */
    lw      $t6,REFRESH_BEFORE($s1)
    lw      $t7,PAUSE_REQUEST($s1)
    addiu   $t8,$t5,-REFRESH_LEAD
.Lgate_wait:
    mfc0    $t4,$9
    subu    $t4,$t4,$t8
    bltz    $t4,.Lgate_wait
     nop
    mfc0    $t8,$9
    beqz    $t7,.Lsettle
     lui    $t9,REFRESH_BIT >> 16
    sw      $t6,0($s7)
    xor     $t6,$t6,$t9
    sw      $t6,16($s6)
    sync
.Lsettle:
    addiu   $t9,$t8,REFRESH_SETTLE
.Lsettle_wait:
    mfc0    $t4,$9
    subu    $t4,$t4,$t9
    bltz    $t4,.Lsettle_wait
     nop
    lw      $t6,16($s6)
    sw      $t6,REFRESH_DURING($s1)
    sw      $t8,PAUSE_START($s1)
#endif
.Lawait:
#ifdef ZERO_FIRST_STORE_COMPARE_TIGHT
    xori    $t8,$s3,OHC_BUSY_AGE
    bnez    $t8,.Lcoarse_await
     nop
    /* Round the compare midpoint toward the earlier stamp to keep
     * odd-width brackets ahead of the falling service shoulder.
     * Skip two CPU slots for each Count of gate slip. */
    subu    $t8,$s4,$t6
    sra     $t8,$t8,1
    addu    $t5,$t5,$t8
    addiu   $t5,$t5,-3
    li      $t9,ACCU_SCRATCH_BASE+OHC_CODE_OFFSET
    addiu   $t9,$t9,.Lalign_tail-zero_phase_work
.Lalign_await:
    mfc0    $t4,$9
    subu    $t4,$t4,$t5
    bltz    $t4,.Lalign_await
     sll    $t8,$t4,3
    sltiu   $t3,$t4,3
    beqz    $t3,.Lreturn
     li     $v0,1
    addu    $t9,$t9,$t8
    jr      $t9
     nop
.Lalign_tail:
    nop
    nop
    nop
    nop
    b       .Lstamps
     nop
.Lcoarse_await:
#endif
    mfc0    $t4,$9
    subu    $t4,$t4,$t5
#ifdef ZERO_FIRST_STORE_COMPARE_TIGHT
    bltz    $t4,.Lcoarse_await
#else
    bltz    $t4,.Lawait
#endif
     nop

    /* Five instructions per 16-byte line, with no MMIO, branches, or
     * observer memory accesses between the timestamps. The register-only
     * eight-line cut retains sensitivity to the opening halfline phase. */
    .macro stores lines
    .rept \lines
        sw      $zero,0($a0)
        sw      $zero,4($a0)
        sw      $zero,8($a0)
        sw      $zero,12($a0)
        addiu   $a0,$a0,LINE_BYTES
    .endr
    .endm

#ifdef ZERO_CROSSING
    mfc0    $s4,$9
    lw      $s5,16($s2)
    mfc0    $t8,$9
    move    $v1,$zero
    jr      $a3
     move   $a2,$zero

.Lbulk:
    mfc0    $t0,$9
    stores  PREFIX_LINES
    mfc0    $t1,$9
    stores  WINDOW_BYTES/LINE_BYTES-PREFIX_LINES
    mfc0    $t2,$9
    b       .Lbody_done
     nop
.Lprobe:
    mfc0    $t0,$9
    stores  PREFIX_LINES
    mfc0    $t1,$9
    lw      $v1,16($s2)
    mfc0    $a2,$9
    stores  WINDOW_BYTES/LINE_BYTES-PREFIX_LINES
    mfc0    $t2,$9
.Lbody_done:
#else
#ifdef ZERO_FIRST_STORE_COMPARE_TIGHT
.Lstamps:
#endif
    mfc0    $t0,$9
#ifdef ZERO_FIRST_STORE
    /* Observe the first allocating store before any other store issues. */
    sw      $zero,0($a0)
    mfc0    $v1,$9
    sw      $zero,4($a0)
    sw      $zero,8($a0)
    sw      $zero,12($a0)
    addiu   $a0,$a0,LINE_BYTES
    stores  PREFIX_LINES-1
#elif defined(ZERO_VICTIM)
    stores  1
    mfc0    $v1,$9
    stores  PREFIX_LINES-1
#else
    stores  PREFIX_LINES
#endif
    mfc0    $t1,$9
    stores  WINDOW_BYTES/LINE_BYTES-PREFIX_LINES
    mfc0    $t2,$9
#endif
    lw      $t3,16($s2)
    mfc0    $t4,$9
#ifdef ZERO_CROSSING
    lw      $t6,0($s7)
    beqz    $t6,.Lrestored
     nop
    sw      $t6,16($s6)
    sync
    sw      $zero,0($s7)
.Lrestored:
    mfc0    $t6,$9
    sw      $t6,PAUSE_STOP($s1)
    sw      $s4,OPEN_LO($s1)
    sw      $s5,OPEN_LINE($s1)
    sw      $t8,OPEN_HI($s1)
    sw      $v1,MID_LINE($s1)
    sw      $a2,MID_HI($s1)
#endif
#ifdef ZERO_FIRST_STORE_COMPARE
    /* Keep the VI edge witnesses in registers through the last store.
     * Uncached report writes would use RDRAM during the launch aperture. */
    sw      $s4,EDGE_LO($s1)
    sw      $t6,EDGE_HI($s1)
    sw      $s5,PREVIOUS($s1)
    sw      $t7,CURRENT($s1)
#endif
    sw      $t0,STORE_START($s1)
    sw      $t1,FIRST_EIGHT($s1)
    sw      $t2,STORE_END($s1)
#ifdef ZERO_VICTIM
    sw      $v1,FIRST_LINE($s1)
#elif defined(ZERO_FIRST_STORE)
    sw      $v1,FIRST_STORE($s1)
#endif
    sw      $t3,END_BEAM($s1)
    sw      $t4,END_BEAM_COUNT($s1)

    /* Read the uncached target before draining its new dirty data. The
     * destination occupies just 64 indices and cannot replace itself. */
    lui     $t0,0x2000
    addu    $t0,$s0,$t0
    lw      $t1,0($t0)
    lw      $t2,WINDOW_BYTES-LINE_BYTES($t0)
    sw      $t1,TARGET_START($s1)
    sw      $t2,TARGET_END($s1)
    move    $t0,$s0
.Ldrain:
    cache   0x01,0($t0)
    addiu   $t0,$t0,LINE_BYTES
    bne     $t0,$a0,.Ldrain
     nop
    sync
    move    $v0,$zero
.Lreturn:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
#if defined(ZERO_CROSSING) || defined(ZERO_FIRST_STORE_COMPARE_TIGHT)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     addiu  $sp,$sp,64
#else
    jr      $ra
     addiu  $sp,$sp,48
#endif
#ifdef ZERO_FIRST_STORE_COMPARE_TIGHT
    .balign 32
.Lprecise_compare:
    /* Arm the next line and use this compare's upper witness to put a
     * contiguous run of Cause reads around that next compare. */
    lw      $s5,16($s2)
    sw      $a2,12($s2)
    sw      $zero,16($s2)
    sync
    addiu   $t5,$t5,OHC_LINE_COUNT-15
    li      $t9,ACCU_SCRATCH_BASE+OHC_CODE_OFFSET
    addiu   $t9,$t9,.Lprecise_tail-zero_phase_work
.Lprecise_wait:
    mfc0    $t4,$9
    subu    $t4,$t4,$t5
    bltz    $t4,.Lprecise_wait
     sll    $t8,$t4,3
    sltiu   $t3,$t4,3
    beqz    $t3,.Lreturn
     li     $v0,1
    addu    $t9,$t9,$t8
    jr      $t9
     nop
.Lprecise_tail:
    nop
    nop
    nop
    nop
    b       .Lprecise_reads
     nop
.Lprecise_reads:
    mfc0    $t0,$9
    .irp reg,$s4,$s6,$s7,$t1,$t2,$t3,$t4,$t5,$t6,$t7,$t8,$a1,$a2,$a3,$v0,$v1
    mfc0    \reg,$13
    .endr
    mfc0    $t9,$9

    /* The Count bookends are 17 CPU cycles apart. They must differ by
     * eight or nine ticks, and the Cause reads must cover both sides
     * of the interrupt. All instructions here are already warm. */
    andi    $s4,$s4,0x400
    bnez    $s4,.Lprecise_fail
     nop
    andi    $v1,$v1,0x400
    beqz    $v1,.Lprecise_fail
     nop
    subu    $t9,$t9,$t0
    addiu   $t9,$t9,-8
    sltiu   $t9,$t9,2
    beqz    $t9,.Lprecise_fail
     nop
    move    $s4,$zero
    .irp reg,$s6,$s7,$t1,$t2,$t3,$t4,$t5,$t6,$t7,$t8,$a1,$a2,$a3,$v0,$v1
    andi    \reg,\reg,0x400
    bnez    \reg,.Lprecise_ready
     addiu  $s4,$s4,1
    .endr
.Lprecise_fail:
    b       .Lreturn
     li     $v0,1
.Lprecise_ready:
    /* First pending read k follows the bookend by k+1 CPU cycles.
     * floor(k/2) through floor(k/2)+1 encloses the transition for
     * either Count half-cycle. Keep the witnesses in registers. */
    srl     $s4,$s4,1
    addu    $s4,$t0,$s4
    b       .Ledge
     addiu  $t5,$s4,1
#endif
    .balign 32
.Lwarm_end:
    .end zero_phase_work
#ifdef ZERO_FIRST_STORE_COMPARE
#ifdef ZERO_FIRST_STORE_COMPARE_TIGHT
    .org    zero_phase_work + OHC_TIGHT_BYTES, 0
#else
    .org    zero_phase_work + OHC_CODE_BYTES, 0
#endif
#endif
