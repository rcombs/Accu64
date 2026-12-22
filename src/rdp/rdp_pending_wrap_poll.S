#include "rdp_pending_wrap_poll.h"
#include "rdram_fixtures.h"

    .set noreorder
    .set noat
    .section .rodata.rdp_pending_wrap_poll,"a",@progbits
    .balign RPW_ICACHE_LINE

    /* Fixed word traffic for a state snapshot. Only t0 is clobbered. */
    .macro copy_state source,dest,offset
    .irp index,0,4,8,12,16,20,24,28,32
    lw      $t0,\index(\source)
    sw      $t0,\offset+\index(\dest)
    .endr
    .endm

    .macro record_event bit,slot
    andi    $v0,$a2,\bit
    beqz    $v0,1f
     nop
    copy_state $a0,$s0,\slot
    copy_state $a1,$s0,\slot+RPW_STATE_BYTES
1:
    .endm

    .macro observer name,layout,step,cadence=0,walk=0
    .globl \name
    .type \name,@object
\name:
    /* a0 trial, a1 epoch, a2 first Count, a3 poll workspace.
       The timed path has no calls or accesses to the C stack. */
    sd      $s0,0($a3)
    sd      $s1,8($a3)
    sd      $s2,16($a3)
    sd      $s3,24($a3)
    sd      $s4,32($a3)
    sd      $s5,40($a3)
    sd      $s6,48($a3)
    sd      $s7,56($a3)
    move    $s0,$a0
    move    $s1,$a1
    move    $s2,$a2
    move    $s3,$a3
    lw      $s4,RPW_THRESHOLD($s3)
    lw      $s5,RPW_NEXT_END($s0)
    move    $s6,$zero
    move    $s7,$zero
    sw      $zero,RPW_POLLS($s3)
    addiu   $a0,$s0,RPW_CUT
    copy_state $a0,$s3,RPW_PREVIOUS
    addiu   $a0,$s3,RPW_PREVIOUS
    addiu   $a1,$s3,RPW_CURRENT
    .if \layout
    sd      $fp,RPW_SAVED_FP($s3)
    lw      $fp,RPW_SNAPSHOT($s3)
    sw      $sp,RPW_STACK($s3)
    .endif
    .if \walk
    sd      $fp,RPW_SAVED_FP($s3)
    move    $fp,$zero
    .endif

    /* Wait in a register-only loop during the late interval. Prime the
       fixed runner just before the first timed slot. */
    addiu   $t1,$s2,-RPW_WARM_COUNTS
1:  mfc0    $t0,$9
    subu    $t0,$t0,$s1
    sltu    $t0,$t0,$t1
    bnez    $t0,1b
     nop
    lui     $t0,%hi(ACCU_SCRATCH_BASE + ACCU_PENDING_WRAP_CODE_OFFSET)
    addiu   $t0,$t0,%lo(ACCU_SCRATCH_BASE + ACCU_PENDING_WRAP_CODE_OFFSET)
    addiu   $t1,$t0,RPW_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,RPW_ICACHE_LINE
    bne     $t0,$t1,1b
     nop

.Lpoll\@:
    mfc0    $t0,$9
    subu    $t0,$t0,$s1
    sltu    $v0,$t0,$s2
    bnez    $v0,.Lpoll\@
     nop

    /* Match the original RCP read order. Do not add unrelated reads to
       the observer. The Count timestamps bracket all seven transactions. */
    mfc0    $t0,$9
    lui     $t9,0xa410
    lw      $t1,8($t9)       /* CURRENT */
    lw      $t2,12($t9)      /* STATUS */
    lw      $t3,0($t9)       /* START */
    lw      $t4,4($t9)       /* END */
    lui     $t9,0xa430
    lw      $t5,8($t9)       /* MI interrupt */
    lui     $t9,0xa404
    lw      $t6,16($t9)      /* SP STATUS */
    lui     $t9,0xa440
    lw      $t7,16($t9)      /* VI CURRENT */
    mfc0    $t8,$9
    subu    $t0,$t0,$s1
    subu    $t8,$t8,$s1
    sw      $t0,0($a1)
    sw      $t8,4($a1)
    sw      $t3,8($a1)
    sw      $t4,12($a1)
    sw      $t1,16($a1)
    sw      $t2,20($a1)
    sw      $t5,24($a1)
    sw      $t6,28($a1)
    sw      $t7,32($a1)
    subu    $v0,$t0,$s2
    sltu    $t9,$s7,$v0
    subu    $t9,$zero,$t9
    xor     $v0,$v0,$s7
    and     $v0,$v0,$t9
    xor     $s7,$s7,$v0

    lw      $v0,RPW_POLLS($s3)
    addiu   $t9,$v0,1
    sltiu   $a3,$v0,1
    bnez    $v0,2f
     sw     $t9,RPW_POLLS($s3)
    copy_state $a1,$s0,RPW_OPEN
2:
    /* Bits 0–3 indicate pending clear, successor entry, terminal CURRENT
       and raw DP. Compute the same predicates with fixed instructions in
       wrap, linear and drained modes. */
    andi    $v0,$t2,0x600
    sltiu   $v1,$v0,1
    xor     $v0,$t4,$s5
    sltiu   $v0,$v0,1
    and     $v0,$v0,$v1
    sltu    $t9,$t1,$s4
    xori    $t9,$t9,1
    and     $v0,$v0,$t9
    sltu    $t9,$s5,$t1
    xori    $t9,$t9,1
    and     $v0,$v0,$t9
    sll     $t9,$v0,1
    or      $v1,$v1,$t9
    xor     $t9,$t1,$s5
    sltiu   $t9,$t9,1
    and     $t9,$t9,$v0
    sll     $t9,$t9,2
    or      $v1,$v1,$t9
    andi    $t9,$t5,0x20
    srl     $t9,$t9,2
    or      $v1,$v1,$t9

    nor     $a2,$s6,$zero
    and     $a2,$a2,$v1
    or      $s6,$s6,$v1
    record_event 1,RPW_EVENTS
    record_event 2,RPW_ENTERED
    record_event 4,RPW_FETCHED
    record_event 8,RPW_IRQ

    andi    $v0,$s6,8
    beqz    $v0,.Ladvance\@
     andi   $v0,$v1,4
    beqz    $v0,.Ladvance\@
     andi   $v0,$t2,0x740
    beqz    $v0,.Lcomplete\@
     nop
.Ladvance\@:
    /* Keep the snapshot-copy workload explicit on every pending poll. */
    copy_state $a1,$a0,0
    .if \layout
    /* Model the old cached IRQ-witness load and previous-MI store at
       controlled addresses. The sampled MI word still reaches the ordinary
       previous state above. This tagged duplicate proves the pair ran. */
    lui     $t9,%hi(ACCU_SCRATCH_BASE + ACCU_PENDING_WRAP_SOURCE_OFFSET)
    lw      $v0,%lo(ACCU_SCRATCH_BASE + ACCU_PENDING_WRAP_SOURCE_OFFSET)($t9)
    xor     $v0,$v0,$t5
    sw      $v0,0($fp)
    .if \cadence
    /* Keep one MI store per pending slot. Both target witnesses share
       a cache line, so changing the selected target adds no traffic. */
    andi    $t9,$fp,RPW_TARGET_BIT
    srl     $t9,$t9,3
    addu    $t9,$t9,$s3
    sw      $t5,RPW_TARGET_MI($t9)
    .globl accu_rdp_pending_wrap_cadence_toggle
accu_rdp_pending_wrap_cadence_toggle:
    xori    $fp,$fp,RPW_TARGET_XOR
    .else
    sw      $t5,RPW_SNAPSHOT_MI($s3)
    .endif
    .endif
    /* Reserve fixed time for the first snapshot and any event records.
       Resume at the next planned slot instead of doing catch-up polls. */
    or      $t9,$a2,$a3
    .if \walk
    /* Seven 193-Count steps and one 185-Count step walk the phase
       without changing the average period or the observation count per cycle. */
    addiu   $fp,$fp,1
    andi    $t0,$fp,7
    sltiu   $t0,$t0,1
    sll     $t0,$t0,3
    addiu   $s2,$s2,RPW_STEP+1
    beqz    $t9,3f
     subu   $s2,$s2,$t0
    .else
    beqz    $t9,3f
     addiu  $s2,$s2,\step
    .endif
    addiu   $s2,$s2,RPW_RECORD_PAUSE
3:  li      $v0,RPW_LIMIT
    sltu    $v0,$s2,$v0
    bnez    $v0,.Lpoll\@
     nop
    move    $v0,$zero
    b       .Lfinish\@
     nop
.Lcomplete\@:
    li      $v0,1
.Lfinish\@:
    copy_state $a1,$s0,RPW_SETTLED
    sw      $s7,RPW_LAG($s3)
    .if \layout
    .if \cadence
    sw      $fp,RPW_SNAPSHOT($s3)
    .endif
    ld      $fp,RPW_SAVED_FP($s3)
    .endif
    .if \walk
    ld      $fp,RPW_SAVED_FP($s3)
    .endif
    ld      $s0,0($s3)
    ld      $s1,8($s3)
    ld      $s2,16($s3)
    ld      $s4,32($s3)
    ld      $s5,40($s3)
    ld      $s6,48($s3)
    ld      $s7,56($s3)
    jr      $ra
     ld     $s3,24($s3)

    .org \name + RPW_CODE_BYTES
    .size \name,.-\name
    .endm

    observer accu_rdp_pending_wrap_poll,0,RPW_STEP
    observer accu_rdp_pending_wrap_layout,1,RPW_LAYOUT_STEP
    observer accu_rdp_pending_wrap_cadence,1,RPW_LAYOUT_STEP,1
    observer accu_rdp_pending_wrap_walk,0,RPW_STEP,0,1

    .section .rodata.accu64.after_scopes.final.5.pending_wrap_word,"a",@progbits
    .balign RPW_ICACHE_LINE
    .globl accu_rdp_pending_wrap_word, accu_rdp_pending_wrap_word_end
    .globl accu_rdp_pending_wrap_word_store
/* a0 epoch, a1 uncached operand, a2 value, a3 fixed record. */
accu_rdp_pending_wrap_word:
    lui     $t0,%hi(ACCU_SCRATCH_BASE + ACCU_PENDING_WRAP_WORD_CODE_OFFSET + RPW_ICACHE_LINE)
    cache   0x14,%lo(ACCU_SCRATCH_BASE + ACCU_PENDING_WRAP_WORD_CODE_OFFSET + RPW_ICACHE_LINE)($t0)
    addiu   $t1,$a0,RPW_EDIT_DEADLINE
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t1
    bltz    $t0,1b
     nop
    .balign RPW_ICACHE_LINE
    mfc0    $t0,$9
accu_rdp_pending_wrap_word_store:
    sw      $a2,0($a1)
    mfc0    $t1,$9
    sync
    mfc0    $t2,$9
    subu    $t0,$t0,$a0
    subu    $t1,$t1,$a0
    subu    $t2,$t2,$a0
    sw      $t0,RPW_EDIT_LO($a3)
    sw      $t1,RPW_EDIT_HI($a3)
    jr      $ra
     sw     $t2,RPW_EDIT_ORDERED($a3)
    .balign RPW_ICACHE_LINE
accu_rdp_pending_wrap_word_end:
