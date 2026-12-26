#include "si_rd64_steered_layout.h"
#include "si_serial_phase.inc"
#include "si_completion_edge.inc"
#include "cpu/count_phase_gate.inc"

#ifdef RDR_ROW_PROBE
#include "si_rd64_row_layout.h"
#ifdef RDR_FIXED_RETURN
#define RDS_IMAGE rdr_fixed_image
#define RDS_END rdr_fixed_end
#define RDS_READ rdr_fixed_rd
#define RDS_LOAD rdr_fixed_load
#define RDS_POLL rdr_fixed_poll
#define RDS_SECTION .rodata.accu64.after_scopes.final.357.si_rd64_row_fixed
#define RDS_LIVE_BYTES RDR_FIXED_TRACE_BYTES
#else
#define RDS_IMAGE rdr_image
#define RDS_END rdr_end
#define RDS_READ rdr_rd
#define RDS_LOAD rdr_load
#define RDS_POLL rdr_poll
#define RDS_SECTION .rodata.accu64.after_scopes.final.356.si_rd64_row
#define RDS_LIVE_BYTES RDR_TRACE_BYTES
#endif
#elif defined(RDC_COLLISION)
#define RDS_IMAGE rdc_image
#define RDS_END rdc_end
#define RDS_READ rdc_rd
#define RDS_LOAD rdc_load
#define RDS_POLL rdc_poll
#define RDS_SECTION .rodata.accu64.after_scopes.final.355.si_rd64_collision
#define RDS_LIVE_BYTES RDC_LIVE_SIZE
#elif defined(RDS_POSTED_PROBE)
#define RDS_IMAGE rds_posted_image
#define RDS_END rds_posted_end
#define RDS_READ rds_posted_rd
#define RDS_LOAD rds_posted_load
#define RDS_POLL rds_posted_poll
#define RDS_SECTION .rodata.accu64.after_scopes.final.357.si_rd64_posted
#define RDS_LIVE_BYTES RDC_LIVE_SIZE
#elif defined(RDS_SUCCESSOR_PROBE)
#define RDS_IMAGE rss_image
#define RDS_END rss_end
#define RDS_READ rss_rd
#define RDS_LOAD rss_load
#define RDS_POLL rss_poll
#define RDS_SECTION .rodata.accu64.after_scopes.final.354.si_rd64_steered
#define RDS_LIVE_BYTES RSS_LIVE_BYTES
#else
#define RDS_IMAGE rds_image
#define RDS_END rds_end
#define RDS_READ rds_rd
#define RDS_LOAD rds_load
#define RDS_POLL rds_poll
#define RDS_SECTION .rodata.accu64.after_scopes.final.354.si_rd64_steered
#define RDS_LIVE_BYTES RDS_LEGACY_LIVE_BYTES
#endif

    .set push
    .set noreorder
    .set noat
    .section RDS_SECTION,"a",@progbits
    .balign 32
    .globl RDS_IMAGE,RDS_END,RDS_READ,RDS_LOAD,RDS_POLL
#ifdef RDS_POSTED_PROBE
    .globl rds_posted_gate,rds_posted_windows,rds_posted_long_slot,rds_posted_long_store
#endif
#ifdef RDS_SUCCESSOR_PROBE
    .globl rss_slot,rss_store_rd,rss_store_wr
#endif

/* a0 = cached trace, a1 = physical destination, a2 = DPC origin,
   a3 = guard-to-offer distance in CPU clocks. The FE-only upload and
   its ACK finish before entry. Cache all code and live lines before
   the first timed guard; the destination reads bypass D-cache. */
RDS_IMAGE:
#if !defined(RDR_ROW_PROBE) && !defined(RDC_COLLISION) && !defined(RDS_POSTED_PROBE)
    /* The legacy paths restore these registers while refresh is
       paused. Put the frame in the same prefilled data-cache span as
       the trace, independent of the caller's stack placement. */
    nop
    sd      $ra,RDS_SAVED_FRAME+0($a0)
    sd      $s0,RDS_SAVED_FRAME+8($a0)
    sd      $s1,RDS_SAVED_FRAME+16($a0)
    sd      $s2,RDS_SAVED_FRAME+24($a0)
    sd      $s3,RDS_SAVED_FRAME+32($a0)
    sd      $s4,RDS_SAVED_FRAME+40($a0)
    sd      $s5,RDS_SAVED_FRAME+48($a0)
    sd      $s6,RDS_SAVED_FRAME+56($a0)
    sd      $s7,RDS_SAVED_FRAME+64($a0)
    sd      $fp,RDS_SAVED_FRAME+72($a0)
#else
    daddiu  $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    sd      $fp,72($sp)
#endif
    lui     $s0,0xa480
    lui     $s1,0xa430
    li      $s2,0xbfc007f8
    lui     $s7,0xa470
    move    $fp,$a3
    move    $s6,$a2
    sw      $a1,0($s0)
    sync

    li      $t0,RDS_CODE
    addiu   $t1,$t0,RDS_END-RDS_IMAGE
.Lwarm_code:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm_code
     nop
    move    $t0,$a0
    addiu   $t1,$a0,RDS_LIVE_BYTES
.Lwarm_trace:
    lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,.Lwarm_trace
     nop
    lw      $s3,RDS_TARGET($a0)
    lw      $s4,RDS_OTHER($a0)
    lw      $s5,RDS_GUARD($a0)
    addiu   $a2,$a0,RDS_HISTORY
    move    $a3,$zero
.Lacquire:
#ifdef RDR_ROW_PROBE
    move    $a3,$zero
#endif
    li      $t9,RDS_CODE
    addiu   $t9,$t9,.Lrunway-RDS_IMAGE
    accu_count_phase_jump $s6
    .rept 5
    nop
    .endr
.Lrunway:
    b       .Lfirst
     nop
.Lfirst:
    si_count_taps $t3,$t4,$t5
    si_save_count RDS_OPEN,$t3,$t4,$t5
    move    $t7,$zero
    move    $t8,$zero
    li      $a3,1
    lw      $t2,0($s2)
    or      $t2,$t2,$zero
    si_count_taps $t3,$t4,$t5
    bne     $t2,$s5,.Lbad
     sw     $t3,0($a2)
    beqz    $s3,.Llocked
     nop
#ifdef RDR_FIXED_RETURN
    sw      $t3,RDR_FIXED_FIRST_GUARD($a0)
#endif
.Lstep:
    move    $s6,$t3
    lw      $t2,0($s2)
    or      $t2,$t2,$zero
    si_count_taps $t3,$t4,$t5
    addiu   $t8,$t8,1
    andi    $t0,$t8,RDS_HISTORY_TAPS-1
    sll     $t0,$t0,2
    addu    $t0,$t0,$a2
    bne     $t2,$s5,.Lbad
     sw     $t3,0($t0)

    /* PXS1 history encoding, 0/01/011 for 31/32/33 words.
       The two-Count tolerance is set by guard observation skew.
       The ring retains every tap needed to reproduce the last 28 bits. */
    subu    $t0,$t3,$s6
    addiu   $t0,$t0,-(31*48-2)
#ifdef RDR_FIXED_RETURN
    /* One byte per interval keeps the entire acquisition in D-cache.
       Reconstruct exact Count differences by adding 31*48-2. */
    addiu   $t2,$t8,-1
    addu    $t2,$t2,$a0
    sb      $t0,RDR_FIXED_HISTORY($t2)
#endif
    sltiu   $t1,$t0,5
    bnez    $t1,.Lmatch
     sll    $t7,$t7,1
    addiu   $t0,$t0,-48
    sltiu   $t1,$t0,5
    bnez    $t1,.Lone
     nop
    addiu   $t0,$t0,-48
    sltiu   $t1,$t0,5
    beqz    $t1,.Lhistory_bad
     nop
    sll    $t7,$t7,1
    ori    $t7,$t7,1
.Lone:
    sll    $t7,$t7,1
    ori    $t7,$t7,1
.Lmatch:
    sltiu   $t0,$t8,28
    bnez    $t0,.Lstep
     nop
    sll     $t0,$t7,4
    srl     $t0,$t0,4
    beq     $t0,$s3,.Llocked
     nop
    beq     $t0,$s4,.Llocked
#ifdef RDR_ROW_PROBE
     sltiu  $t0,$t8,RDR_HISTORY_BUDGET
    bnez    $t0,.Lstep
     nop
    b       .Lordinary
     nop
#else
     sltiu  $t0,$t8,PXS_LIMIT
    bnez    $t0,.Lstep
     nop
#endif
.Lhistory_bad:
    si_save_count RDS_REFERENCE,$t3,$t4,$t5
    sw      $t8,RDS_STEPS($a0)
    b       .Lbad
     sw     $t7,RDS_MASK($a0)

.Llocked:
    si_save_count RDS_REFERENCE,$t3,$t4,$t5
    sw      $t8,RDS_STEPS($a0)
    sw      $t7,RDS_MASK($a0)
    subu    $t4,$t4,$t3
    addiu   $t4,$t4,-1
    addu    $t4,$t4,$fp
    srl     $v0,$t4,1
    addu    $v0,$v0,$t3
    andi    $v1,$t4,1

    /* Pause only after acquisition. No RI transaction occurs from
       the read offer through retirement and the recovery train. The
       launch gate leaves time for an already-started refresh to drain. */
#ifdef RDR_ROW_PROBE
    lw      $t0,RDR_FALLBACK($a0)
    bnez    $t0,.Loffer
     lui    $s4,2
#ifdef RDR_FIXED_RETURN
    lw      $t0,RDR_FIXED_DIRECT($a0)
    beqz    $t0,.Lfixed_bank
     addiu  $t9,$v0,-RDR_FIXED_PAUSE_LEAD
    b       .Lbank
     addiu  $t9,$v0,-(RDR_FIXED_EDGE_AIM+RDR_PAUSE_LO)
#else
    b       .Lbank
     addiu  $t9,$v0,-(RDR_BANK_SETTLE+66)
#endif
#else
    b       .Lbank_gate
     lui    $s4,2
#endif
.Lpause:
    and     $t1,$t0,$s4
    sw      $t0,RDS_RI_BEFORE($a0)
    beqz    $t1,.Lbad
     li     $a3,2
#if defined(RDC_COLLISION) || (!defined(RDR_ROW_PROBE) && !defined(RDS_POSTED_PROBE))
    xor     $t1,$t0,$s4
    mfc0    $t3,$9
    sw      $t1,16($s7)
#else
    xor     $t0,$t0,$s4
#ifdef RDR_FIXED_RETURN
    lw      $t1,RDR_FALLBACK($a0)
    bnez    $t1,.Lpause_write
     nop
    move    $s6,$v0
    move    $s3,$v1
    move    $t6,$t0
    addiu   $v0,$t9,-1
    bal     .Lgate
     move   $v1,$zero
    move    $v0,$s6
    move    $v1,$s3
    move    $t0,$t6
.Lpause_write:
#endif
    mfc0    $t3,$9
    sw      $t0,16($s7)
#endif
    sync
    lw      $t0,16($s7)
    sw      $t3,RDS_PAUSE_START($a0)
    sw      $t0,RDS_RI_PAUSED($a0)
#if defined(RDC_COLLISION) || (!defined(RDR_ROW_PROBE) && !defined(RDS_POSTED_PROBE))
    bne     $t0,$t1,.Lrestore
     nop
#else
    and     $t1,$t0,$s4
    bnez    $t1,.Lrestore
     nop
#endif
#ifdef RDR_ROW_PROBE
    lw      $t1,RDR_FALLBACK($a0)
    bnez    $t1,.Lacquire
     lw     $s6,RDR_ORIGIN($a0)
.Loffer:
#endif
    li      $fp,0x1fc007c0
#ifdef RDS_POSTED_PROBE
rds_posted_gate:
#endif
    bal     .Lgate
     nop
    si_count_taps $t0,$t1,$t2
RDS_READ:
    sw      $fp,4($s0)
    sync
#ifdef RDS_SUCCESSOR_PROBE
    si_count_taps $t3,$t4,$t5
    si_save_count RSS_FIRST_RETURN,$t3,$t4,$t5
#endif
#ifdef RDR_FIXED_RETURN
    si_count_taps $t3,$t4,$t5
    si_save_count RDR_FIXED_OFFER_RETURN,$t3,$t4,$t5
#endif
    si_save_count RDS_OFFER,$t0,$t1,$t2
    move    $s3,$t0
    subu    $s4,$t1,$t0
    addiu   $s4,$s4,-1
#ifdef RDR_ROW_PROBE
    /* The sham uses a warmed cached word. At the same instruction the
       physical primers read exactly one uncached word, then the second
       gate keeps the load opening independent of the primer response. */
    lw      $s5,RDR_PRIMER($a0)
    beqz    $s5,.Lterminal
     nop
    addiu   $v0,$s3,RDR_PRIME_AT/2
    bal     .Lgate
     move   $v1,$s4
    si_count_taps $t3,$t4,$t5
    lw      $t2,0($s5)
    or      $t2,$t2,$zero
    si_count_taps $t6,$t7,$t8
    si_save_count RDR_PRIME_OPEN,$t3,$t4,$t5
    si_save_count RDR_PRIME_CLOSE,$t6,$t7,$t8
    sw      $t2,RDR_PRIME_VALUE($a0)

    /* VR4300 UM §§4.6.5 and 6.3.3. The dependent OR precedes the
       close triplet. Destination and guard loads use the same PC. */
    lw      $t0,RDR_LOAD_AT($a0)
    addu    $t0,$t0,$s4
    srl     $v0,$t0,1
    addu    $v0,$v0,$s3
    lw      $s6,RDS_ADDRESS($a0)
    li      $a3,3
    bal     .Lgate
     andi   $v1,$t0,1
    si_count_taps $t3,$t4,$t5
RDS_LOAD:
    lw      $t2,0($s6)
    or      $t2,$t2,$zero
    si_count_taps $t6,$t7,$t8
    si_save_count RDS_NEG,$t3,$t4,$t5
    si_save_count (RDS_NEG+12),$t6,$t7,$t8
    sw      $t2,RDS_LAST_LOAD_CLOSE($a0)
#elif !defined(RDS_SUCCESSOR_PROBE)
    lw      $s6,RDS_ADDRESS($a0)
    beqz    $s6,.Lterminal
     lw     $fp,RDS_SENTINEL($a0)
#ifdef RDC_COLLISION
    /* One dependent RAM load per visit. Both addresses use the same PC.
       Use the offer's Count half and retain both sample triplets before
       storing the trace (VR4300 UM §§4.6.5 and 6.3.3). */
    lw      $t0,RDC_LOAD_AT($a0)
    addu    $t0,$t0,$s4
    srl     $v0,$t0,1
    addu    $v0,$v0,$s3
    li      $a3,3
    bal     .Lgate
     andi   $v1,$t0,1
    si_count_taps $t3,$t4,$t5
RDS_LOAD:
    lw      $t2,0($s6)
    or      $t2,$t2,$zero
    si_count_taps $t6,$t7,$t8
    si_save_count RDC_LOAD_OPEN,$t3,$t4,$t5
    si_save_count RDC_LOAD_CLOSE,$t6,$t7,$t8
    sw      $t2,RDC_LOAD_VALUE($a0)
#else
    lw      $s5,RDS_PAYLOAD($a0)
    li      $a3,3
    addiu   $v0,$s3,RDS_FIRST_LOAD/2
    bal     .Lgate
     move   $v1,$s4

    /* A warmed loop brackets the first uncached destination change.
       The dependent use closes each load (VR4300 UM §4.6.5). */
    move    $v0,$zero
    move    $v1,$zero
    move    $k0,$zero
    move    $k1,$zero
    move    $t5,$zero
    move    $t6,$zero
.Lload:
    mfc0    $t0,$9
RDS_LOAD:
    lw      $t1,0($s6)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    beq     $t1,$s5,.Lpayload
     nop
    bne     $t1,$fp,.Lbad_value
     nop
    bnez    $k0,.Lbad_value
     nop
    move    $v0,$t0
    b       .Lload_next
     move   $v1,$t2
.Lpayload:
    bnez    $k0,.Lload_next
     move   $t5,$t1
    move    $k0,$t0
    b       .Lload_next
     move   $k1,$t2
.Lbad_value:
    li      $t6,1
.Lload_next:
    subu    $t3,$t2,$s3
    sltiu   $t3,$t3,RDS_LAST_LOAD/2
    bnez    $t3,.Lload
     nop
    sw      $v0,RDS_NEG($a0)
    sw      $v1,RDS_NEG+4($a0)
    sw      $k0,RDS_POS($a0)
    sw      $k1,RDS_POS+4($a0)
    sw      $t5,RDS_LOAD_VALUE($a0)
    sw      $t6,RDS_LOAD_FLAGS($a0)
    sw      $t2,RDS_LAST_LOAD_CLOSE($a0)
#endif
#endif

.Lterminal:
    /* The same terminal poll and offer-relative opening in both arms.
       The common completion macro stays in registers until both edges. */
    li      $a3,4
    addiu   $v0,$s3,RDS_TERMINAL/2-(PRF_POLL_SKEW+1)/2
    xori    $v1,$s4,1
    addu    $v0,$v0,$s4
    addiu   $a2,$a0,RDS_EDGES
    bal     .Lgate
     nop
    si_count_taps $t0,$t1,$t2
    bal     .Ledges
     move   $a1,$s3
    sw      $v1,RDS_FIRST_POLL($a0)

#ifdef RDS_SUCCESSOR_PROBE
    /* Both terminal observers have closed. ACK and stage the same
       second address in every treatment before the one-slot crossover. */
    bal     .Lsuccessor_ack
     addiu  $a2,$a0,RDS_ACK
    sw      $t0,RDS_DRAM($a0)
    lw      $fp,RSS_DESTINATION($a0)
    lw      $s6,RSS_OPERATION($a0)
    sw      $fp,0($s0)
    sync
    li      $fp,0x1fc007c0
    lw      $t0,RSS_GATE($a0)
    beqz    $t0,.Lsuccessor_issue
     move   $t9,$zero
    addu    $t0,$t0,$s4
    srl     $v0,$t0,1
    addu    $v0,$v0,$s3
    bal     .Lgate
     andi   $v1,$t0,1
.Lsuccessor_issue:
    si_count_taps $t0,$t1,$t2
rss_slot:
RDS_LOAD:
    lw      $t9,0($s2)
    or      $t9,$t9,$zero
    sync
    si_count_taps $t3,$t4,$t5
    si_save_count RSS_OFFER,$t0,$t1,$t2
    si_save_count RSS_RETURN,$t3,$t4,$t5
    beqz    $s6,.Lsuccessor_recovery
     sw     $t9,RSS_VALUE($a0)
    move    $s3,$t0
    addiu   $a2,$a0,RSS_EDGES
    bal     .Ledges
     move   $a1,$s3
    sw      $v1,RSS_FIRST_POLL($a0)
.Lsuccessor_recovery:
    li      $a3,5
    lw      $s5,RDS_GUARD($a0)
    addiu   $t8,$a0,RSS_RECOVERY
    li      $t7,RSS_RECOVERY_TAPS
#else
    /* The short dependent recovery train runs before ACK, as in PXS1. */
    li      $a3,5
    lw      $s5,RDS_GUARD($a0)
    addiu   $t8,$a0,RDS_RECOVERY
    li      $t7,RDS_RECOVERY_TAPS
#endif
.Lrecovery:
    lw      $t2,0($s2)
    or      $t2,$t2,$zero
    si_count_taps $t3,$t4,$t5
    sw      $t3,0($t8)
    sw      $t4,4($t8)
    sw      $t5,8($t8)
    bne     $t2,$s5,.Lbad
     nop
    addiu   $t8,$t8,12
    addiu   $t7,$t7,-1
    bnez    $t7,.Lrecovery
     nop

#ifdef RDS_SUCCESSOR_PROBE
    beqz    $s6,.Lsuccessor_done
     nop
    bal     .Lsuccessor_ack
     addiu  $a2,$a0,RSS_ACK
    sw      $t0,RSS_DRAM($a0)
.Lsuccessor_done:
    b       .Lrestore
     move   $a3,$zero
.Lsuccessor_ack:
    mfc0    $t0,$9
    sw      $zero,24($s0)
    sync
    lw      $t1,24($s0)
    lw      $t2,8($s1)
    mfc0    $t3,$9
    sw      $t0,0($a2)
    sw      $t3,4($a2)
    sw      $t1,8($a2)
    sw      $t2,12($a2)
    jr      $ra
     lw     $t0,0($s0)
#else
    mfc0    $t0,$9
    sw      $zero,24($s0)
    sync
    lw      $t1,24($s0)
    lw      $t2,8($s1)
    mfc0    $t3,$9
    sw      $t0,RDS_ACK($a0)
    sw      $t3,RDS_ACK+4($a0)
    sw      $t1,RDS_ACK+8($a0)
    sw      $t2,RDS_ACK+12($a0)
    lw      $t0,0($s0)
    sw      $t0,RDS_DRAM($a0)
    b       .Lrestore
     move   $a3,$zero
#endif

.Lgate:
    si_gate_count .Lbad
.Ledges:
#ifdef RDS_SUCCESSOR_PROBE
    si_completion_edges .Lbad,RSS_LIMIT,RDS_POLL
#else
    si_completion_edges .Lbad,RDS_LIMIT,RDS_POLL
#endif
.Lbad:
    lw      $t0,RDS_PAUSE_START($a0)
    beqz    $t0,.Lreturn
     nop
#if !defined(RDR_ROW_PROBE) && !defined(RDC_COLLISION)
.Lrestore:
    move    $a1,$s7
    b       .Lunstack
     li     $a2,1
.Lreturn:
    move    $a2,$zero
.Lunstack:
    /* Restore the saved frame before enabling RI refresh. The copied
       worker keeps all return state in registers through recovery. */
#ifdef RDS_POSTED_PROBE
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    ld      $fp,72($sp)
    beqz    $a2,.Lreturned
     daddiu $sp,$sp,80
#else
    ld      $ra,RDS_SAVED_FRAME+0($a0)
    ld      $s0,RDS_SAVED_FRAME+8($a0)
    ld      $s1,RDS_SAVED_FRAME+16($a0)
    ld      $s2,RDS_SAVED_FRAME+24($a0)
    ld      $s3,RDS_SAVED_FRAME+32($a0)
    ld      $s4,RDS_SAVED_FRAME+40($a0)
    ld      $s5,RDS_SAVED_FRAME+48($a0)
    ld      $s6,RDS_SAVED_FRAME+56($a0)
    ld      $s7,RDS_SAVED_FRAME+64($a0)
    ld      $fp,RDS_SAVED_FRAME+72($a0)
    beqz    $a2,.Lreturned
     nop
#endif

    lw      $t0,16($a1)
    lui     $t1,2
    or      $t1,$t1,$t0
    mfc0    $t2,$9
    sw      $t1,16($a1)
    sync
    sw      $t0,RDS_RI_AFTER($a0)
    sw      $t2,RDS_PAUSE_END($a0)
    move    $t3,$t0
    move    $t6,$t2
    li      $a2,RDS_RESUME_EDGES
    li      $v1,RDS_RESUME_LIMIT

    /* Complete the normal fast BANK sweep before the next cached
       or uncached readback. The pause endpoint closes the test's
       timing window before recovery begins. */
.Lresume_bank:
    mfc0    $t4,$9
    subu    $t5,$t4,$t2
    sltiu   $t5,$t5,RDS_RESUME_TIMEOUT
    beqz    $t5,.Lresume_timeout
     subu   $t5,$t4,$t6
    sltu    $t5,$t5,$v1
    beqz    $t5,.Lresume_timeout
     nop
    lw      $t0,16($a1)
    xor     $t1,$t0,$t3
    srl     $t1,$t1,16
    andi    $t1,$t1,1
    bnez    $t1,.Lresume_edge
     nop
    .rept 12
    nop
    .endr
    b       .Lresume_bank
     nop
.Lresume_edge:
    mfc0    $t2,$9
    addiu   $a2,$a2,-1
    bnez    $a2,.Lresume_bank
     move   $t3,$t0
    sw      $t2,RDS_RESUME_BANK($a0)
.Lresume_drain:
    mfc0    $t4,$9
    subu    $t5,$t4,$t2
    sltiu   $t5,$t5,RDS_RESUME_SETTLE
    bnez    $t5,.Lresume_drain
     nop
    b       .Lreturned
     nop
.Lresume_timeout:
    bnez    $a3,.Lreturned
     nop
    li      $a3,6
.Lreturned:
    jr      $ra
     move   $v0,$a3
#else
.Lrestore:
    /* The separate collision and row fixtures keep their own BANK
       reference and use their original restoration path. */
    lw      $t0,16($s7)
    lui     $t1,2
    or      $t1,$t1,$t0
    mfc0    $t2,$9
    sw      $t1,16($s7)
    sync
    sw      $t0,RDS_RI_AFTER($a0)
    sw      $t2,RDS_PAUSE_END($a0)
.Lreturn:
    move    $v0,$a3
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    ld      $fp,72($sp)
    jr      $ra
     daddiu $sp,$sp,80
#endif
#ifdef RDR_ROW_PROBE
.Lordinary:
    /* After the finite history window, acquire BANK before starting
       an ordinary exchange. Its final guard is independent of whether
       the sampled history contained position 76. No DMA has run yet. */
    sw      $t8,RDR_EXPIRED_STEPS($a0)
    sw      $t7,RDR_EXPIRED_MASK($a0)
    li      $t0,1
    sw      $t0,RDR_FALLBACK($a0)
    move    $s3,$zero
    lui     $s4,2
    mfc0    $t9,$9
    addiu   $t9,$t9,RDR_BANK_DEADLINE
.Lbank:
    mfc0    $t6,$9
    lw      $t7,16($s7)
.Lbank_poll:
    mfc0    $t3,$9
    lw      $t0,16($s7)
    mfc0    $t4,$9
    subu    $t5,$t9,$t4
    bltz    $t5,.Lbank_late
     li     $a3,6
    xor     $t5,$t0,$t7
    srl     $t5,$t5,16
    andi    $t5,$t5,1
#ifdef RDR_FIXED_RETURN
    beqz    $t5,.Lbank_continue
     nop
    lw      $t5,RDR_FIXED_BANK($a0)
    srl     $t1,$t0,16
    andi    $t1,$t1,1
    beq     $t5,$t1,.Lbank_found
     nop
    move    $t7,$t0
.Lbank_continue:
#else
    bnez    $t5,.Lbank_found
     nop
#endif
    .rept 12
    nop
    .endr
    b       .Lbank_poll
     move   $t6,$t3
.Lbank_found:
    sw      $t6,RDR_BANK_LO($a0)
    sw      $t4,RDR_BANK_HI($a0)
#ifdef RDR_FIXED_RETURN
    lw      $t1,RDR_FALLBACK($a0)
    bnez    $t1,.Lbank_delay
     lw     $t1,RDR_FIXED_DIRECT($a0)
    beqz    $t1,.Lbank_delay
     nop
    /* Keep the historical pause lead when possible. Otherwise wait
       for the selected transition to settle, shortening the pause
       without moving the offer. */
    addiu   $t9,$t4,RDR_FIXED_EDGE_AIM
    addiu   $t6,$v0,-RDR_FIXED_PAUSE_LEAD
    subu    $t5,$t9,$t6
    bgez    $t5,.Ldirect_check
     nop
    move    $t9,$t6
.Ldirect_check:
    subu    $t5,$t9,$t4
    sltiu   $t5,$t5,RDR_FIXED_EDGE_LAST+1
    beqz    $t5,.Lbank_late
     nop
    b       .Lpause
     nop
.Lbank_delay:
#endif
    addiu   $t4,$t4,RDR_BANK_SETTLE
.Lbank_settle:
    mfc0    $t3,$9
    subu    $t5,$t3,$t4
    bltz    $t5,.Lbank_settle
     nop
    lw      $t3,16($s7)
    bne     $t0,$t3,.Lbad
     nop
    b       .Lpause
     nop
.Lbank_late:
    lw      $t0,RDR_FALLBACK($a0)
    bnez    $t0,.Lbad
     lw     $t8,RDS_STEPS($a0)
    sltiu   $t0,$t8,RDR_HISTORY_BUDGET
    lw      $t7,RDS_MASK($a0)
    lw      $t3,RDS_REFERENCE($a0)
    beqz    $t0,.Lordinary
     lw     $s4,RDS_OTHER($a0)
#ifndef RDR_FIXED_RETURN
    /* As in the BANK-qualified first-beat control, change the
       cadence after missing the guarded window, before another
       history sample. VI fetches remain disabled. */
    lui     $t1,0xa440
    lw      $t2,0x1c($t1)
    addiu   $t2,$t2,-1
    andi    $t2,$t2,RDR_H_TOTAL_MAX-RDR_H_TOTAL_MIN
    ori     $t2,$t2,RDR_H_TOTAL_MIN
    sw      $t2,0x1c($t1)
    sll     $t0,$t2,16
    or      $t0,$t0,$t2
    sw      $t0,0x20($t1)
    sync
#endif
    b       .Lstep
     li     $a3,1
#endif
#ifdef RDR_FIXED_RETURN
.Lfixed_bank:
    /* The measured period and a fresh rising edge identify which
       BANK would be live at the original 356-Count pause lead.
       Skip the guard entirely while refresh is still enabled if
       its projected landing is outside the safe interior. */
    lw      $t0,RDR_FIXED_BANK_ORIGIN($a0)
    lw      $t1,RDR_FIXED_BANK_PERIOD($a0)
    subu    $t0,$t9,$t0
    dsll    $t0,$t0,RDC_BANK_SHIFT
    ddivu   $zero,$t0,$t1
    mfhi    $t4
    dsrl    $t4,$t4,RDC_BANK_SHIFT
    sltiu   $t5,$t4,RDR_FIXED_BANK_FIRST
    bnez    $t5,.Lbank_late
     sltiu  $t5,$t4,RDR_FIXED_BANK_LAST+1
    beqz    $t5,.Lbank_late
     nop
    mflo    $t5
    andi    $t5,$t5,1
    lw      $t1,RDR_FIXED_BANK($a0)
    beq     $t5,$t1,.Lbank_late
     addiu  $t6,$t9,-40
.Lfixed_wait:
    mfc0    $t5,$9
    subu    $t5,$t5,$t6
    bltz    $t5,.Lfixed_wait
     nop
    lw      $t0,16($s7)
    srl     $t5,$t0,16
    andi    $t5,$t5,1
    bne     $t5,$t1,.Lbank_late
     nop
    b       .Lpause
     nop
#endif
#ifndef RDR_ROW_PROBE
/* Keep the RD64B offer at its guard-relative gate. Place the refresh
   register access in the interior of a calibrated horizontal period. */
#if defined(RDC_COLLISION) || defined(RDS_POSTED_PROBE)
#define BANK_FIRST RDC_BANK_FIRST
#define BANK_LAST RDC_BANK_LAST
#define FIRST_PAUSE RDC_FIRST_PAUSE
#else
#define BANK_FIRST RDS_BANK_FIRST
#define BANK_LAST RDS_BANK_LAST
#define FIRST_PAUSE RDS_FIRST_PAUSE
#endif
.Lbank_gate:
    addiu   $t3,$t3,FIRST_PAUSE
    lw      $t0,RDC_BANK_ORIGIN($a0)
    lw      $t1,RDC_BANK_PERIOD($a0)
    subu    $t0,$t3,$t0
    dsll    $t0,$t0,RDC_BANK_SHIFT
    ddivu   $zero,$t0,$t1
    mfhi    $t4
    dsrl    $t4,$t4,RDC_BANK_SHIFT
    sltiu   $t5,$t4,BANK_FIRST
    bnez    $t5,.Lbank_advance
     sltiu  $t5,$t4,BANK_LAST+1
    bnez    $t5,.Lbank_wait
     nop
    srl     $t1,$t1,RDC_BANK_SHIFT
    addu    $t3,$t3,$t1
.Lbank_advance:
    addiu   $t3,$t3,BANK_FIRST
    subu    $t3,$t3,$t4
.Lbank_wait:
    mfc0    $t5,$9
    subu    $t5,$t5,$t3
    bltz    $t5,.Lbank_wait
     nop
    lw      $t0,16($s7)
    b       .Lpause
     nop
#endif
#ifdef RDS_POSTED_PROBE
    /* The return to the offer window takes seventeen clocks from the
       long predecessor slot. RD64B issues seven clocks later. */
.Lposted_gate:
    move    $t9,$ra
    addiu   $v0,$v0,-9
    bal     .Lgate
     addiu  $v1,$v1,1
rds_posted_long_slot:
    nop
    .rept RDS_POSTED_LONG_GAP-10
    nop
    .endr
    jr      $t9
     nop
#endif
    .balign 32
RDS_END:
#ifdef RDS_SUCCESSOR_PROBE
rss_store_rd:
    sw      $fp,4($s0)
rss_store_wr:
    sw      $fp,16($s0)
#endif
#ifdef RDS_POSTED_PROBE
rds_posted_long_store:
    sw      $a1,0($s0)

    /* Install this window before launch. Two pre-offer taps identify
       the Count half while the cached trace store hits a prewarmed
       line. The last tap bounds CPU return through SYNC. See VR4300
       User's Manual §§4.9 and 6.3.3. */
    .macro rds_posted_window gap
    /* Encode BAL relative to its destination in the copied image. */
    .word   0x04110000 | ((.Lposted_gate-rds_posted_gate-4)/4 & 0xffff)
    nop
    mfc0    $t0,$9
    .if \gap == 6
    sw      $a1,0($s0)
    .else
    nop
    .endif
    nop
    mfc0    $t1,$9
    sw      $t0,RDS_OFFER($a0)
    nop
    .if \gap == 1
    sw      $a1,0($s0)
    .else
    nop
    .endif
    sw      $fp,4($s0)
    sync
    mfc0    $t2,$9
    sw      $t1,RDS_OFFER+4($a0)
    sw      $t2,RDS_OFFER+8($a0)
    .endm
rds_posted_windows:
    rds_posted_window 0
    rds_posted_window RDS_POSTED_LONG_GAP
    rds_posted_window 6
    rds_posted_window 1
#endif
    .set pop
