#include "si_rd64_steered_layout.h"
#include "si_serial_phase.inc"
#include "si_completion_edge.inc"
#include "cpu/count_phase_gate.inc"

#ifdef RDC_COLLISION
#define RDS_IMAGE rdc_image
#define RDS_END rdc_end
#define RDS_READ rdc_rd
#define RDS_LOAD rdc_load
#define RDS_POLL rdc_poll
#else
#define RDS_IMAGE rds_image
#define RDS_END rds_end
#define RDS_READ rds_rd
#define RDS_LOAD rds_load
#define RDS_POLL rds_poll
#endif

    .set push
    .set noreorder
    .set noat
#ifdef RDC_COLLISION
    .section .rodata.accu64.after_scopes.final.355.si_rd64_collision,"a",@progbits
#else
    .section .rodata.accu64.after_scopes.final.354.si_rd64_steered,"a",@progbits
#endif
    .balign 32
    .globl RDS_IMAGE,RDS_END,RDS_READ,RDS_LOAD,RDS_POLL

/* a0 = cached trace, a1 = physical destination, a2 = DPC origin,
   a3 = guard-to-offer distance in CPU clocks. The FE-only upload and
   its ACK finish before entry. Cache all code and trace lines before
   the first timed guard; the destination reads bypass D-cache. */
RDS_IMAGE:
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
#ifdef RDC_COLLISION
    addiu   $t1,$a0,RDC_LIVE_SIZE
#else
    addiu   $t1,$a0,RDS_TRACE_SIZE
#endif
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
     sltiu  $t0,$t8,PXS_LIMIT
    bnez    $t0,.Lstep
     nop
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

    /* Pause after qualifying the guard and observe RI again after ACK. */
#ifdef RDC_COLLISION
    b       .Lbank_gate
     lui    $s4,2
.Lpause:
#else
    lui     $s4,2
    lw      $t0,16($s7)
#endif
    and     $t1,$t0,$s4
    sw      $t0,RDS_RI_BEFORE($a0)
    beqz    $t1,.Lbad
     li     $a3,2
#ifdef RDC_COLLISION
    xor     $t1,$t0,$s4
    mfc0    $t3,$9
    sw      $t1,16($s7)
#else
    xor     $t0,$t0,$s4
    mfc0    $t3,$9
    sw      $t0,16($s7)
#endif
    sync
    lw      $t0,16($s7)
    sw      $t3,RDS_PAUSE_START($a0)
    sw      $t0,RDS_RI_PAUSED($a0)
#ifdef RDC_COLLISION
    bne     $t0,$t1,.Lrestore
     nop
#else
    and     $t1,$t0,$s4
    bnez    $t1,.Lrestore
     nop
#endif
    li      $fp,0x1fc007c0
    bal     .Lgate
     nop
    si_count_taps $t0,$t1,$t2
RDS_READ:
    sw      $fp,4($s0)
    sync
    si_save_count RDS_OFFER,$t0,$t1,$t2
    move    $s3,$t0
    subu    $s4,$t1,$t0
    addiu   $s4,$s4,-1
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

    /* The short dependent recovery train runs before ACK, as in PXS1. */
    li      $a3,5
    lw      $s5,RDS_GUARD($a0)
    addiu   $t8,$a0,RDS_RECOVERY
    li      $t7,RDS_RECOVERY_TAPS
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

.Lgate:
    si_gate_count .Lbad
.Ledges:
    si_completion_edges .Lbad,RDS_LIMIT,RDS_POLL
.Lbad:
    lw      $t0,RDS_PAUSE_START($a0)
    beqz    $t0,.Lreturn
     nop
.Lrestore:
    /* Restore automatic refresh on success and all bounded failures.
       The guarded fault handler covers exceptions in the copied code. */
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
#ifdef RDC_COLLISION
/* Keep the RD64B offer at its guard-relative gate. Place the refresh
   register access in the interior of a calibrated horizontal period. */
.Lbank_gate:
    addiu   $t3,$t3,RDC_FIRST_PAUSE
    lw      $t0,RDC_BANK_ORIGIN($a0)
    lw      $t1,RDC_BANK_PERIOD($a0)
    subu    $t0,$t3,$t0
    dsll    $t0,$t0,RDC_BANK_SHIFT
    ddivu   $zero,$t0,$t1
    mfhi    $t4
    dsrl    $t4,$t4,RDC_BANK_SHIFT
    sltiu   $t5,$t4,RDC_BANK_FIRST
    bnez    $t5,.Lbank_advance
     sltiu  $t5,$t4,RDC_BANK_LAST+1
    bnez    $t5,.Lbank_wait
     nop
    srl     $t1,$t1,RDC_BANK_SHIFT
    addu    $t3,$t3,$t1
.Lbank_advance:
    addiu   $t3,$t3,RDC_BANK_FIRST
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
    .balign 32
RDS_END:
    .set pop
