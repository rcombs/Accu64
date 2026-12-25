#include "si_parser_rd64_layout.h"
#include "si_serial_phase.inc"
#include "si_completion_edge.inc"

#ifdef PRD_FIRST_DATA
#include "si_rd64_first_data_layout.h"
#include "cpu/count_phase_gate.inc"
#define PRD_IMAGE si_rd64_first_data_image
#define PRD_END si_rd64_first_data_end
#define PRD_WRITE si_rd64_first_data_wr
#define PRD_READ si_rd64_first_data_rd
#elif defined(PRD_PHASE_SWEEP)
#define PRD_IMAGE si_parser_phase_image
#define PRD_END si_parser_phase_end
#define PRD_WRITE si_parser_phase_wr
#define PRD_READ si_parser_phase_rd
#else
#define PRD_IMAGE si_parser_rd64_image
#define PRD_END si_parser_rd64_end
#define PRD_WRITE si_parser_rd64_wr
#define PRD_READ si_parser_rd64_rd
#endif

    .set push
    .set noreorder
    .set noat
#ifdef PRD_FIRST_DATA
    .section .rodata.accu64.after_scopes.final.353.si_rd64_first_data,"a",@progbits
    .globl si_rd64_first_data_load,si_rd64_first_data_poll
#elif defined(PRD_PHASE_SWEEP)
    .section .rodata.accu64.after_scopes.final.351.si_parser_phase,"a",@progbits
    .globl si_parser_phase_poll
#else
    .section .rodata.accu64.after_scopes.final.350.si_parser_rd64,"a",@progbits
    .globl si_parser_rd64_lw
#endif
    .balign 32
    .globl PRD_IMAGE,PRD_END,PRD_WRITE,PRD_READ

    .macro prd_ack offset
    mfc0    $t0,$9
    sw      $zero,24($s0)
    sync
    lw      $t1,24($s0)
    lw      $t2,8($s1)
    mfc0    $t3,$9
    sw      $t0,\offset($a0)
    sw      $t3,\offset+4($a0)
    sw      $t1,\offset+8($a0)
    sw      $t2,\offset+12($a0)
    andi    $t1,$t1,0x1003
    andi    $t2,$t2,2
    or      $t1,$t1,$t2
    bnez    $t1,.Lbad
     nop
    .endm

/* a0 is the cached trace, a1/a2 the physical source/destination.
   PRD1 takes a Count age and the PRD_LW_MODE bit in a3. PRF1 takes
   the offer phase and the initial observation offset in CPU clocks.
   PFD1 takes the DPC Count origin in a3. Its args in the first trace
   line are the uncached observation address and its initial/target words. */
PRD_IMAGE:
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
    lui     $s0,0xa480
    lui     $s1,0xa430
    li      $s2,0xbfc007c0
    li      $fp,0x1fc007c0
#ifdef PRD_FIRST_DATA
    move    $s5,$a3
    move    $s6,$a2
#elif defined(PRD_PHASE_SWEEP)
    andi    $s5,$a3,0xff
    move    $s6,$a2
    srl     $s7,$a3,PRF_SAMPLE_SHIFT
#else
    andi    $s5,$a3,0xffff
    move    $s6,$a2
    srl     $s7,$a3,16
#endif
    sw      $a1,0($s0)
    sync

    li      $t0,PUC_CODE
    addiu   $t1,$t0,PRD_END-PRD_IMAGE
.Lwarm_code:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm_code
     nop
    move    $t0,$a0
#ifdef PRD_FIRST_DATA
    addiu   $t1,$a0,PFD_TRACE_SIZE
#else
    addiu   $t1,$a0,PRD_TRACE_SIZE
#endif
.Lwarm_trace:
    lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,.Lwarm_trace
     nop

    mfc0    $t3,$9
.Lquiet:
    mfc0    $t0,$9
    subu    $t0,$t0,$t3
    sltiu   $t0,$t0,PRD_QUIET
    bnez    $t0,.Lquiet
     nop
    /* The same quiet PIF word as PPC1 anchors both offers. The
       Count triplets resolve the half-rate timer (VR4300 UM §6.3.3). */
#ifdef PRD_FIRST_DATA
    /* With this runway the requested gate value zero starts the
       Count triplet at DPC phase 4. LW issues seven clocks later. */
    move    $a3,$zero
    li      $t9,PUC_CODE
    addiu   $t9,$t9,.Lpfd_runway-PRD_IMAGE
    accu_count_phase_jump $s5
    .rept 5
    nop
    .endr
.Lpfd_runway:
    b       .Lpfd_guard
     nop
.Lpfd_guard:
    si_count_taps $t4,$t5,$t6
#endif
    lw      $t3,56($s2)
    or      $t3,$t3,$zero
    si_count_taps $s3,$t1,$t2
    sw      $t3,PRD_GUARD($a0)
    si_save_count PRD_REFERENCE,$s3,$t1,$t2
#ifdef PRD_FIRST_DATA
    si_save_count PFD_PRE_GUARD,$t4,$t5,$t6
#endif
    subu    $s4,$t1,$s3
    addiu   $s4,$s4,-1
    ori     $a3,$zero,1
    addiu   $v0,$s3,PRD_WR_GAP
    bal     .Lgate
     move   $v1,$s4
    si_count_taps $t0,$t1,$t2
PRD_WRITE:
    sw      $fp,16($s0)
    sync
    si_save_count PRD_WR_OFFER,$t0,$t1,$t2
    move    $a1,$t0
    bal     .Ledges
     addiu  $a2,$a0,PRD_WR_EDGE
    ori     $a3,$zero,2
    prd_ack PRD_WR_ACK

#ifndef PRD_PHASE_SWEEP
    bnez    $s7,.Lread_gate
     nop
#endif
    sw      $s6,0($s0)
    sync
#ifdef PRD_PHASE_SWEEP
    /* Count is half-rate. Carry an odd phase through the Count half
       before gating the first tap at WR + 27648 Count + phase clocks. */
    ori     $a3,$zero,3
#ifdef PRD_FIRST_DATA
    addiu   $t0,$s4,PFD_PHASE
#else
    addu    $t0,$s4,$s5
#endif
    srl     $v0,$t0,1
    addu    $v0,$v0,$s3
    addiu   $v0,$v0,PRD_SETTLED+PRD_WR_GAP
    bal     .Lgate
     andi   $v1,$t0,1
#else
.Lread_gate:
    ori     $a3,$zero,3
    addu    $v0,$s3,$s5
    addiu   $v0,$v0,PRD_WR_GAP-1
    bal     .Lgate
     move   $v1,$s4
    bnez    $s7,.Lcpu
     nop
#endif
    si_count_taps $t0,$t1,$t2
PRD_READ:
    sw      $fp,4($s0)
    sync
    si_save_count PRD_READ_OFFER,$t0,$t1,$t2
    move    $a1,$t0
#ifdef PRD_FIRST_DATA
    /* Preserve the first offer through both observation windows. Early
       loads target KSEG1 and the dependent use closes each load bracket
       (VR4300 UM §4.6.5). Neither polling loop touches RI or the stack. */
    move    $s5,$t0
    subu    $s6,$t1,$t0
    addiu   $s6,$s6,-1
    lw      $s7,PFD_NEG_OPEN($a0)
    beqz    $s7,.Lpfd_terminal
     nop
    lw      $fp,PFD_NEG_CLOSE($a0)
    lw      $a2,PFD_POS_OPEN($a0)
    ori     $a3,$zero,6
    addiu   $v0,$s5,PFD_FIRST/2
    bal     .Lgate
     move   $v1,$s6
    move    $v0,$zero
    move    $v1,$zero
    move    $k0,$zero
    move    $k1,$zero
    move    $t5,$zero
    move    $t6,$zero
    move    $t9,$zero
.Lpfd_early:
    mfc0    $t0,$9
si_rd64_first_data_load:
    lw      $t1,0($s7)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    bnez    $k0,.Lpfd_arrived
     addiu  $t6,$t6,1
    beq     $t1,$fp,.Lpfd_guard_value
     nop
    bne     $t1,$a2,.Lpfd_bad_value
     nop
    move    $k0,$t0
    move    $k1,$t2
    b       .Lpfd_next
     move   $t5,$t1
.Lpfd_arrived:
    beq     $t1,$a2,.Lpfd_next
     nop
.Lpfd_bad_value:
    b       .Lpfd_next
     ori    $t9,$zero,1
.Lpfd_guard_value:
    move    $v0,$t0
    move    $v1,$t2
.Lpfd_next:
    subu    $t3,$t2,$s5
    sltiu   $t0,$t3,PFD_LAST/2
    bnez    $t0,.Lpfd_early
     nop
    bnez    $k0,.Lpfd_save
     nop
    beq     $fp,$a2,.Lpfd_save
     nop
    /* Preserve a delayed transfer without grading its phase or slot.
       Keep the overall PRD timeout even if the word never arrives. */
    sltiu   $t0,$t3,PRD_LIMIT
    bnez    $t0,.Lpfd_early
     nop
.Lpfd_save:
    sw      $v0,PFD_NEG_OPEN($a0)
    sw      $v1,PFD_NEG_CLOSE($a0)
    sw      $k0,PFD_POS_OPEN($a0)
    sw      $k1,PFD_POS_CLOSE($a0)
    sw      $t5,PFD_VALUE($a0)
    sw      $t2,PFD_LAST_CLOSE($a0)
    sw      $t6,PFD_SAMPLES($a0)
    sw      $t9,PFD_UNEXPECTED($a0)
    sltiu   $t0,$t3,PRD_LIMIT
    beqz    $t0,.Lbad
     nop
.Lpfd_terminal:
    addiu   $v0,$s5,PFD_TERMINAL/2
    beqz    $s7,.Lpfd_terminal_gate
     subu   $t3,$t2,$s5
    sltiu   $t0,$t3,PFD_FIXED_LIMIT/2
    bnez    $t0,.Lpfd_terminal_gate
     nop
    addiu   $v0,$t2,PFD_TERMINAL_DWELL/2
.Lpfd_terminal_gate:
    ori     $a3,$zero,7
    addiu   $v0,$v0,-(PRF_POLL_SKEW+1)/2
    xori    $v1,$s6,1
    addu    $v0,$v0,$s6
    addiu   $a2,$a0,PRD_RD_EDGE
    bal     .Lgate
     nop
    si_count_taps $s5,$s6,$s7
    bal     .Ledges
     ori    $a3,$zero,4
    sw      $v1,PFD_TERMINAL_FIRST($a0)
#elif defined(PRD_PHASE_SWEEP)
    /* Keep the offer and poll PCs fixed. Delay the first sample in
       registers, and keep its phase witness live until both edges. */
    ori     $a3,$zero,6
    subu    $t1,$t1,$t0
    addiu   $t1,$t1,-1-PRF_POLL_SKEW
    addu    $t1,$t1,$s7
    srl     $v0,$t1,1
    addu    $v0,$v0,$t0
    addiu   $a2,$a0,PRD_RD_EDGE
    bal     .Lgate
     andi   $v1,$t1,1
    si_count_taps $s5,$s6,$s7
    bal     .Ledges
     ori    $a3,$zero,4
    si_save_count PRF_FIRST,$s5,$s6,$s7
    sw      $v1,PRD_LW_VALUE($a0)
#else
    ori     $a3,$zero,4
    bal     .Ledges
     addiu  $a2,$a0,PRD_RD_EDGE
#endif
    ori     $a3,$zero,5
    prd_ack PRD_RD_ACK
    lw      $t0,0($s0)
    b       .Lsuccess
     sw     $t0,PRD_DRAM($a0)

#ifndef PRD_PHASE_SWEEP
.Lcpu:
    si_count_taps $t0,$t1,$t2
si_parser_rd64_lw:
    lw      $t3,56($s2)
    or      $t3,$t3,$zero
    si_count_taps $t4,$t5,$t6
    si_save_count PRD_READ_OFFER,$t0,$t1,$t2
    si_save_count PRD_LW_CLOSE,$t4,$t5,$t6
    sw      $t3,PRD_LW_VALUE($a0)
#endif
.Lsuccess:
    b       .Lreturn
     move   $v0,$zero

.Lgate:
    si_gate_count .Lbad
.Ledges:
#ifdef PRD_FIRST_DATA
    si_completion_edges .Lbad,PRD_LIMIT,si_rd64_first_data_poll
#elif defined(PRD_PHASE_SWEEP)
    si_completion_edges .Lbad,PRD_LIMIT,si_parser_phase_poll
#else
    si_completion_edges .Lbad,PRD_LIMIT
#endif
.Lbad:
    move    $v0,$a3
.Lreturn:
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
    .balign 32
PRD_END:
    .set pop
