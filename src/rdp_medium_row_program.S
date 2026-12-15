#include "rdp_medium_row_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.3.medium_rsp,"a",@progbits
    .balign 16
    .globl accu_medium_rsp,accu_medium_rsp_end,accu_medium_offer
    .globl accu_medium_pre,accu_medium_post,accu_medium_probe,accu_medium_signal,accu_medium_drain
accu_medium_rsp:
    lw      $1,MEDIUM_INPUT($zero)
    lw      $2,MEDIUM_INPUT+4($zero)
    lw      $3,MEDIUM_INPUT+8($zero)
    lw      $4,MEDIUM_INPUT+12($zero)
    ori     $5,$zero,MEDIUM_LOCAL
    ori     $8,$zero,0x10              /* SET_INTR */
    ori     $9,$zero,0x410             /* SET_SIG0 and optional SET_INTR */
    ori     $10,$zero,0x1010           /* SET_SIG1 and optional SET_INTR */
    or      $12,$zero,$zero
    .rept 32
    nop
    .endr
.Lmedium_row:
    mtc0    $5,$0
    mtc0    $1,$1
accu_medium_pre:
    mtc0    $9,$4
accu_medium_offer:
    mtc0    $2,$2
accu_medium_post:
    mtc0    $10,$4
    jr      $3
     nop
    .rept 160
    nop
    .endr
accu_medium_probe:
    nop
accu_medium_signal:
    nop
accu_medium_drain:
    ori     $7,$zero,8192
.Lmedium_busy:
    mfc0    $6,$6
    beqz    $6,.Lmedium_row_end
     addiu  $7,$7,-1
    bnez    $7,.Lmedium_busy
     nop
    b       .Lmedium_done
     nop
.Lmedium_row_end:
    addiu   $4,$4,-1
    bgtz    $4,.Lmedium_row
     nop
.Lmedium_done:
    sw      $12,MEDIUM_RESULT($zero)
    sw      $4,MEDIUM_RESULT+4($zero)
    break   0
accu_medium_rsp_end:

    .section .rodata.accu64.after_scopes.final.3.medium_cpu,"a",@progbits
    .balign 32
    .globl accu_medium_cpu,accu_medium_cpu_end,accu_medium_cpu_release,accu_medium_cpu_read
    .globl accu_medium_cpu_dpc
    /* Linked as a branch-relative image and installed at a fixed I-cache index.
       a0 points to inputs, a1 to post-aperture output, and a2 is the
       installed entry address used to prefill the timed lines. */
accu_medium_cpu:
    addiu   $t7,$a2,accu_medium_cpu_end-accu_medium_cpu
0:  cache   0x14,0($a2)
    addiu   $a2,$a2,32
    bne     $a2,$t7,0b
     nop
    lw      $a2,MEDIUM_PLAN_DP_END($a0)
    lw      $a3,MEDIUM_PLAN_CPU_AGE($a0)
    lw      $t0,MEDIUM_PLAN_ADDR($a0)
    lw      $t1,MEDIUM_PLAN_CAUSE($a0)
    lui     $t2,0xa404
    lui     $t3,0xa410
    ori     $t4,$zero,1                /* SP clear HALT */
    ori     $v1,$zero,0x2bc1          /* Register-only tap marker */
    or      $t8,$zero,$zero
    or      $t9,$zero,$zero
    .balign 32
    mfc0    $v0,$9
accu_medium_cpu_release:
    sw      $t4,16($t2)
    sync
    mfc0    $t4,$9

1:  mfc0    $t7,$9
    subu    $t7,$t7,$v0
    sltiu   $t7,$t7,MEDIUM_END_AGE
    bnez    $t7,1b
     nop
    mfc0    $t5,$9
accu_medium_cpu_dpc:
    bnezl   $a2,2f
     sw     $a2,4($t3)
2:  sync
    mfc0    $t6,$9
    beqz    $t1,.Lmedium_fixed
     nop

.Lmedium_cause:
    mfc0    $a0,$9
    mfc0    $v1,$13
    mfc0    $a2,$9
    andi    $t7,$v1,0x400
    bnez    $t7,.Lmedium_park
     subu   $t7,$a2,$v0
    or      $t8,$a0,$zero
    sltiu   $t7,$t7,MEDIUM_CAUSE_TIMEOUT
    bnez    $t7,.Lmedium_cause
     or     $t9,$a2,$zero
    b       .Lmedium_park
     nop

.Lmedium_fixed:
3:  mfc0    $t7,$9
    subu    $t7,$t7,$v0
    subu    $t7,$t7,$a3
    bltz    $t7,3b
     nop
    mfc0    $a0,$9
accu_medium_cpu_read:
    bnezl   $t0,4f
     lw     $v1,0($t0)
4:  mfc0    $a2,$9
.Lmedium_park:
5:  mfc0    $t7,$9
    subu    $t7,$t7,$v0
    sltiu   $t7,$t7,MEDIUM_WAIT
    bnez    $t7,5b
     nop
    sw      $v0,MEDIUM_CLOCK_RELEASE($a1)
    sw      $t4,MEDIUM_CLOCK_RELEASE+4($a1)
    sw      $t5,MEDIUM_CLOCK_END($a1)
    sw      $t6,MEDIUM_CLOCK_END+4($a1)
    sw      $a0,MEDIUM_CLOCK_TAP($a1)
    sw      $a2,MEDIUM_CLOCK_TAP+4($a1)
    sw      $t8,MEDIUM_CLOCK_NEGATIVE($a1)
    sw      $t9,MEDIUM_CLOCK_NEGATIVE+4($a1)
    jr      $ra
     sw     $v1,MEDIUM_CLOCK_VALUE($a1)
    .balign 32
accu_medium_cpu_end:
    .org accu_medium_cpu + MEDIUM_CODE_BYTES,0

    .section .rodata.accu64.after_scopes.final.3.medium_paired_rsp,"a",@progbits
    .balign 16
    .globl accu_medium_pair_tail,accu_medium_pair_end
accu_medium_pair_tail:
    nop                               /* Patched observation slot: LW + 1. */
    nop                               /* Patched observation slot: LW + 2. */
    mtc0    $8,$4                     /* Common marker at LW + 3. */
    ori     $7,$zero,8192
.Lmedium_pair_busy:
    mfc0    $6,$6
    beqz    $6,.Lmedium_pair_done
     addiu  $7,$7,-1
    bnez    $7,.Lmedium_pair_busy
     nop
    b       .Lmedium_pair_store       /* Keep rows_left nonzero on timeout. */
     nop
.Lmedium_pair_done:
    or      $4,$zero,$zero
.Lmedium_pair_store:
    sw      $12,MEDIUM_RESULT($zero)
    sw      $4,MEDIUM_RESULT+4($zero)
    sw      $13,MEDIUM_BUSY_BEFORE($zero)
    sw      $14,MEDIUM_BUSY_AFTER($zero)
    break   0
accu_medium_pair_end:
    .set pop

    .section .rodata.accu64.after_scopes.final.24.medium_queue_rsp,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 16
    .globl accu_medium_queue_rsp, accu_medium_queue_end
    .globl accu_medium_queue_first, accu_medium_queue_ready, accu_medium_queue_before
    .globl accu_medium_queue_offer, accu_medium_queue_immediate, accu_medium_queue_after
    .globl accu_medium_queue_probe, accu_medium_queue_signal
accu_medium_queue_rsp:
    lw      $1,MEDIUM_INPUT($zero)       /* First source. */
    lw      $2,MEDIUM_INPUT+4($zero)
    lw      $3,MEDIUM_INPUT+8($zero)     /* Entry in the pre-offer runway. */
    lw      $4,MEDIUM_INPUT+12($zero)    /* Second source. */
    lw      $5,MEDIUM_INPUT+16($zero)
    lw      $6,MEDIUM_INPUT+20($zero)    /* Entry in the observation runway. */
    ori     $7,$zero,MEDIUM_LOCAL
    ori     $8,$zero,0x10                /* SET_INTR */
    ori     $9,$zero,MEDIUM_QUEUE_LOCAL
    or      $12,$zero,$zero
    .org accu_medium_queue_rsp + 42 * 4,0
    mtc0    $7,$0
    mtc0    $1,$1
accu_medium_queue_first:
    mtc0    $2,$2
    jr      $3
     nop
    .rept 160
    nop
    .endr
accu_medium_queue_ready:
    mtc0    $9,$0
    mtc0    $4,$1
accu_medium_queue_before:
    nop                                /* Pre-offer marker or BUSY witness. */
accu_medium_queue_offer:
    mtc0    $5,$2
accu_medium_queue_immediate:
    nop                                /* First post-offer slot or marker. */
accu_medium_queue_after:
    nop                                /* Marker for the immediate observer. */
    jr      $6
     nop
    .rept 160
    nop
    .endr
accu_medium_queue_probe:
    nop                                /* Independent fixed-PC late observer. */
accu_medium_queue_signal:
    nop
    .macro medium_queue_wait
    ori     $7,$zero,8192
1:
    mfc0    $10,$6
    mfc0    $11,$5
    or      $10,$10,$11
    beqz    $10,2f
     addiu  $7,$7,-1
    bnez    $7,1b
     nop
    b       3f
     ori    $7,$zero,1
2:
    or      $7,$zero,$zero
3:
    .endm
    .macro medium_queue_drain paired
    medium_queue_wait
    sw      $12,MEDIUM_RESULT($zero)
    sw      $7,MEDIUM_RESULT+4($zero)
    .if \paired
    sw      $13,MEDIUM_BUSY_BEFORE($zero)
    .endif
    break   0
    .endm
    medium_queue_drain 0
accu_medium_queue_end:
    .set pop

    .section .rodata.accu64.after_scopes.final.27.medium_queue_pair,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .globl accu_medium_queue_pairs, accu_medium_queue_pairs_end
accu_medium_queue_pairs:
    nop                                /* Reciprocal second tap, r13. */
    mtc0    $8,$4                      /* Marker after both samples. */
    medium_queue_drain 1
accu_medium_queue_pairs_end:
    .set pop

    .section .rodata.accu64.after_scopes.final.28.medium_third_rsp,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .globl accu_medium_third_inputs, accu_medium_third_inputs_end
    .globl accu_medium_third_rsp, accu_medium_third_writes, accu_medium_third_offer
    .globl accu_medium_third_tail_before, accu_medium_third_tail_after, accu_medium_third_end
accu_medium_third_inputs:
    lw      $18,MEDIUM_THIRD_INPUT($zero)
    lw      $19,MEDIUM_THIRD_INPUT+4($zero)
    lw      $20,MEDIUM_THIRD_INPUT+8($zero)
accu_medium_third_inputs_end:
accu_medium_third_rsp:
    nop
    mfc0    $15,$1                     /* DRAM_ADDR at -5. */
    mfc0    $14,$5                     /* FULL at -4. */
accu_medium_third_tail_before:
    lw      $16,MEDIUM_LOCAL($zero)    /* Predecessor tail at -3. */
accu_medium_third_writes:
    mtc0    $18,$0
    mtc0    $19,$1
accu_medium_third_offer:
    mtc0    $20,$2
    mfc0    $12,$5                     /* FULL at +1. */
    mfc0    $13,$1                     /* DRAM_ADDR at +2. */
accu_medium_third_tail_after:
    lw      $17,MEDIUM_LOCAL($zero)    /* Predecessor tail at +3. */
    mtc0    $8,$4                      /* Count-bracketed marker at +4. */
    medium_queue_wait
    sw      $14,MEDIUM_THIRD_RESULT($zero)
    sw      $15,MEDIUM_THIRD_RESULT+4($zero)
    sw      $16,MEDIUM_THIRD_RESULT+8($zero)
    sw      $12,MEDIUM_THIRD_RESULT+12($zero)
    sw      $13,MEDIUM_THIRD_RESULT+16($zero)
    sw      $17,MEDIUM_THIRD_RESULT+20($zero)
    sw      $7,MEDIUM_THIRD_RESULT+24($zero)
    break   0
accu_medium_third_end:
    .set pop

#include "rdp_medium_mixed_layout.h"

    .section .rodata.accu64.after_scopes.final.63.medium_mixed_rsp,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 16
    .globl accu_mixed_rsp, accu_mixed_rsp_end, accu_mixed_first_addr, accu_mixed_first_marker
    .globl accu_mixed_first, accu_mixed_second_addr, accu_mixed_second, accu_mixed_immediate
    .globl accu_mixed_short_marker, accu_mixed_probe, accu_mixed_signal
accu_mixed_rsp:
    lw      $1,MIXED_INPUT($zero)       /* First DRAM, length, local address. */
    lw      $2,MIXED_INPUT+4($zero)
    lw      $7,MIXED_INPUT+8($zero)
    lw      $3,MIXED_INPUT+12($zero)    /* Entry in the successor runway. */
    lw      $4,MIXED_INPUT+16($zero)    /* Second DRAM, length, local address. */
    lw      $5,MIXED_INPUT+20($zero)
    lw      $9,MIXED_INPUT+24($zero)
    lw      $6,MIXED_INPUT+28($zero)    /* Entry in the observation runway. */
    ori     $8,$zero,0x10              /* SET_INTR. */
    or      $12,$zero,$zero
    or      $13,$zero,$zero
    .org accu_mixed_rsp + 42 * 4,0
accu_mixed_first_addr:
    mtc0    $7,$0
    mtc0    $1,$1
accu_mixed_first_marker:
    nop
    jr      $3
accu_mixed_first:
     mtc0   $2,$2                      /* Delay slot keeps the tight gap at 3. */
    .rept MIXED_DRAIN_GAP
    nop
    .endr
accu_mixed_second_addr:
    mtc0    $9,$0
    mtc0    $4,$1
accu_mixed_second:
    mtc0    $5,$3
accu_mixed_immediate:
    nop                                /* Second +1, or the offer marker. */
    jr      $6
accu_mixed_short_marker:
     nop                               /* Signal after a second +1 tap. */
    .rept MIXED_MAX_SLOT-MIXED_LATE_SLOT
    nop
    .endr
accu_mixed_probe:
    nop
accu_mixed_signal:
    nop
    medium_queue_wait
    sw      $12,MIXED_RESULT($zero)
    sw      $13,MIXED_RESULT+4($zero)
    sw      $7,MIXED_RESULT+8($zero)
    break   0
accu_mixed_rsp_end:
    .set pop
