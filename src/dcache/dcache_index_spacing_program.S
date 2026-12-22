#include "dcache_index_spacing.h"
#include "rdp/rdp_startup.h"

    .set noreorder
    .section .rodata.accu_index_spacing_runner,"a",@progbits
    .balign INDEX_SPACING_I_LINE
    .macro runner name,fourth,count=0
    .globl \name
    .type \name,@object
\name:
    /* a0 cache lines, a1 uncached trace, a2 warmed generated body.
       a3 packs the selected line count, dirty flag and ordered-read flag.
       Use registers only until invalidation is checked. */
    li      $v1,INDEX_SPACING_BEAM_DELAY
    .if \count
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    li      $s0,ACCU_SCRATCH_BASE+ACCU_INDEX_SPACING_RUNNER_OFFSET
    addiu   $s0,$s0,.Lissue_slide\@+4-\name
    andi    $s6,$a3,INDEX_SPACING_COUNT_SLIDE
    srl     $s6,$s6,10
    .endif
    andi    $t6,$a3,0xff
    andi    $t4,$a3,INDEX_SPACING_DIRTY_FLAG
    andi    $a3,$a3,INDEX_SPACING_READ_FLAG
    beqz    $a3,.Lselect_order\@
     lui    $t0,0x2000
    addiu   $a3,$a0,INDEX_SPACING_READ_OFFSET-INDEX_SPACING_DATA_OFFSET
    or      $a3,$a3,$t0
.Lselect_order\@:
    /* Finish generated-code fills before priming the measured D-cache lines.
       The rest of the runner uses disjoint I-cache indices. */
    addiu   $t0,$a0,INDEX_SPACING_CODE_OFFSET-INDEX_SPACING_DATA_OFFSET
    addiu   $t1,$t0,(INDEX_SPACING_CODE_BYTES-1) & -INDEX_SPACING_I_LINE
1:  cache   0x14,0($t0)
    bne     $t0,$t1,1b
     addiu  $t0,$t0,INDEX_SPACING_I_LINE

    li      $t1,INDEX_SPACING_LINES
    subu    $t6,$t1,$t6
    move    $t0,$a0
    move    $t1,$zero
    move    $t9,$zero
    lui     $t8,0x2000
.Lprime\@:
    cache   0x01,0($t0)
    sync
    lw      $t2,0($t0)
    ori     $t3,$t1,INDEX_SPACING_INITIAL
    sltiu   $t5,$t1,INDEX_SPACING_LINES
    beqz    $t5,.Lprime_backing\@
     move   $t7,$t3
    sltu    $t5,$t1,$t6
    bnez    $t5,.Lprime_backing\@
     nop
    ori     $t7,$t1,INDEX_SPACING_DIRTY
    .if \fourth
    xori    $t5,$t1,INDEX_SPACING_LINES-1
    bnez    $t5,.Lprime_backing\@
     nop
    /* Both arms start with the same final word in backing RAM. */
    .else
    bnez    $t4,.Lprime_backing\@
     nop
    .endif
    move    $t3,$t7
.Lprime_backing\@:
    xor     $t2,$t2,$t3
    or      $t9,$t9,$t2
    beq     $t3,$t7,.Lcheck_prime\@
     nop
    sw      $t7,0($t0)
.Lcheck_prime\@:
    .if \fourth
    xori    $t5,$t1,INDEX_SPACING_LINES-1
    bnez    $t5,.Lcheck_data\@
     nop
    /* A same-value store changes only the writeback state. Then seed
       identical backing in both arms without replacing the cached data. */
    beqz    $t4,.Lsample_fourth\@
     nop
    sw      $t7,0($t0)
.Lsample_fourth\@:
    ori     $t3,$t1,INDEX_SPACING_INITIAL
    or      $t5,$t0,$t8
    sw      $t3,0($t5)
    sync
    cache   0x05,0($t0)
    nop
    nop
    nop
.Lcheck_data\@:
    .endif
    lw      $t2,0($t0)
    xor     $t2,$t2,$t7
    or      $t9,$t9,$t2
    or      $t5,$t0,$t8
    lw      $t2,0($t5)
    xor     $t2,$t2,$t3
    or      $t9,$t9,$t2
    addiu   $t1,$t1,1
    sltiu   $t2,$t1,INDEX_SPACING_LINES+1
    bnez    $t2,.Lprime\@
     addiu  $t0,$t0,INDEX_SPACING_LINE_BYTES
    sw      $t9,IX_PRIME_ERRORS($a1)
    .if \fourth
    or      $t6,$t6,$t4           /* Keep the fourth-line state across the timed body. */
    .endif

    li      $t0,ACCU_SCRATCH_BASE+ACCU_INDEX_SPACING_RUNNER_OFFSET
    .if \fourth
    .globl accu_index_publication_warm_limit
accu_index_publication_warm_limit:
    .endif
    addiu   $t1,$t0,.Ltimed_end\@-\name
    addiu   $t0,$t0,.Lcause_edge\@-\name
2:  cache   0x14,0($t0)
    bne     $t0,$t1,2b
     addiu  $t0,$t0,INDEX_SPACING_I_LINE
    b       .Lcause_edge\@
     lui    $t0,0xa440

    /* Keep the calibrated IRQ observer at its fixed cache indices. */
    .org \name + 0x160
.Lcause_edge\@:
    /* Read the beam and acknowledge the old VI IRQ before timing the
       next marker. The Cause poll and timed gates use only registers. */
    lw      $t4,16($t0)
    sw      $t4,IX_LINE_AT_ARM($a1)
    sw      $zero,16($t0)
    sync
    mfc0    $t3,$9
    li      $t7,2000000
    /* The VI ACK takes time to propagate through MI to Cause. */
.Lcause_wait_clear\@:
    mfc0    $t9,$9
    mfc0    $t4,$13
    andi    $t4,$t4,INDEX_SPACING_CAUSE_IP2
    beqz    $t4,.Lcause_poll\@
     subu   $t4,$t9,$t3
    sltiu   $t4,$t4,128
    bnez    $t4,.Lcause_wait_clear\@
     nop
    b       .Lcause_timeout\@
     nop
.Lcause_poll\@:
    mfc0    $t2,$9
    mfc0    $t4,$13
    andi    $t4,$t4,INDEX_SPACING_CAUSE_IP2
    bnez    $t4,.Lcause_found\@
     subu   $t4,$t2,$t3
    sltu    $t4,$t4,$t7
    bnez    $t4,.Lcause_poll\@
     move   $t9,$t2
.Lcause_timeout\@:
    .if \count
    b       .Lrestore\@
     li     $v0,1
    .else
    jr      $ra
     li     $v0,1
    .endif
.Lcause_found\@:
    mfc0    $v0,$9
    addu    $t5,$v0,$v1
    addiu   $t5,$t5,-INDEX_SPACING_ISSUE_AGE
    .if \fourth
    .globl accu_index_publication_branch
accu_index_publication_branch:
    .endif
    move    $t0,$v1
    /* A later phase may move the common gate's epoch into the future. */
    .if \fourth
    .globl accu_index_publication_epoch
accu_index_publication_epoch:
    .endif
.Lcause_epoch\@:
    mfc0    $t2,$9
    subu    $t2,$t2,$t5
    bltz    $t2,.Lcause_epoch\@
     nop

    .balign INDEX_SPACING_I_LINE
.Lissue_gate\@:
    mfc0    $t1,$9
    subu    $t2,$t1,$t5
    .if \count
    sltiu   $t2,$t2,INDEX_SPACING_ISSUE_AGE-7
    .else
    sltiu   $t2,$t2,INDEX_SPACING_ISSUE_AGE
    .endif
    bnez    $t2,.Lissue_gate\@
     nop
    .if \count
    /* Retain the polarity of a pair of adjacent reads. The opening
       stamp is twelve slots past the first read if the pad is skipped. */
    mfc0    $s1,$9
    mfc0    $t1,$9
    nop
    nop
    subu    $t1,$t1,$s1
    xor     $t1,$t1,$s6
    andi    $t1,$t1,1
    sll     $t1,$t1,2
    subu    $t1,$s0,$t1
    jr      $t1
     nop
.Lissue_slide\@:
    nop
    mfc0    $s1,$9
    .endif
    mfc0    $t7,$9
    jalr    $v1,$a2
     nop
    mfc0    $t8,$9

    /* Hold the ordered-access phase against the same VI edge, and
       record the actual dwell since the end of the CACHE burst. */
    .if \count
    /* Preserve the first gate read as the adjacent closing-half witness. */
    mfc0    $s2,$9
    subu    $t2,$s2,$t5
    sltiu   $t2,$t2,INDEX_SPACING_ORDER_AGE
    beqz    $t2,.Lorder_select\@
     nop
    .endif
.Lorder_gate\@:
    mfc0    $t1,$9
    subu    $t2,$t1,$t5
    sltiu   $t2,$t2,INDEX_SPACING_ORDER_AGE
    bnez    $t2,.Lorder_gate\@
     nop
    .if \count
.Lorder_select\@:
    .endif
    beqz    $a3,.Lorder_sync\@
    .if \count
     mfc0   $s3,$9
    .else
     nop
    .endif
    mfc0    $t1,$9
    lw      $t4,0($a3)
    or      $t4,$t4,$zero
    mfc0    $t2,$9
    .if \count
    mfc0    $s4,$9
    .endif
    b       .Lfinish\@
     nop
.Lorder_sync\@:
    mfc0    $t1,$9
    sync
    or      $t4,$zero,$zero
    mfc0    $t2,$9
    .if \count
    mfc0    $s4,$9
    .endif
    b       .Lfinish\@
     nop
.Lfinish\@:
    sync
    mfc0    $t3,$9
    .if \count
    mfc0    $s5,$9
    sw      $s1,IX_ISSUE_PREVIOUS($a1)
    sw      $s2,IX_ISSUE_NEXT($a1)
    sw      $s3,IX_ORDER_PREVIOUS($a1)
    sw      $s4,IX_ORDER_NEXT($a1)
    sw      $s5,IX_SYNC_NEXT($a1)
    .else
    nop
    .endif
    lui     $t0,0xa440
    sw      $t9,IX_EDGE_BEFORE($a1)
    sw      $v0,IX_EDGE_AFTER($a1)
    lw      $t5,16($t0)
    sw      $t5,IX_LINE_AFTER_ORDER($a1)
    /* Leave the IRQ pending for the C-side witness. */
    lw      $t5,16($t0)
    sw      $t7,IX_ISSUE_BEGIN($a1)
    sw      $t8,IX_ISSUE_END($a1)
    sw      $t1,IX_ORDER_BEGIN($a1)
    sw      $t2,IX_ORDER_END($a1)
    sw      $t3,IX_SYNC_END($a1)
    sw      $t4,IX_ORDER_VALUE($a1)
    sw      $t5,IX_LINE_END($a1)
    .balign INDEX_SPACING_I_LINE
.Ltimed_end\@:
    .if \fourth
    andi    $a2,$t6,INDEX_SPACING_DIRTY_FLAG
    andi    $t6,$t6,0xff
    .endif
    /* A clean guard line is also primed, but the timed code never
       visits it. Its retained value controls the invalidation check. */
    move    $t0,$a0
    lui     $t8,0x2000
    move    $t1,$zero
    move    $t7,$zero
    move    $t9,$zero
.Lverify\@:
    or      $t3,$t0,$t8
    lw      $t2,0($t3)
    sltu    $t4,$t1,$t6
    sltiu   $t5,$t1,INDEX_SPACING_LINES
    beqz    $t5,.Lverify_initial\@
     nop
    .if \fourth
    bnez    $t4,.Lverify_initial\@
     nop
    xori    $a3,$t1,INDEX_SPACING_LINES-1
    bnez    $a3,.Lverify_dirty\@
     nop
    bnez    $a2,.Lverify_dirty\@
     nop
    .else
    beqz    $t4,.Lverify_dirty\@
     nop
    .endif
.Lverify_initial\@:
    b       .Lverify_backing\@
     ori    $t4,$t1,INDEX_SPACING_INITIAL
.Lverify_dirty\@:
    ori     $t4,$t1,INDEX_SPACING_DIRTY
.Lverify_backing\@:
    xor     $t2,$t2,$t4
    or      $t7,$t7,$t2
    ori     $t2,$t1,INDEX_SPACING_REFILL
    sw      $t2,0($t3)
    sync
    lw      $t4,0($t0)
    bnez    $t5,.Lverify_cache\@
     nop
    ori     $t2,$t1,INDEX_SPACING_INITIAL
.Lverify_cache\@:
    xor     $t4,$t4,$t2
    or      $t9,$t9,$t4
    addiu   $t1,$t1,1
    sltiu   $t2,$t1,INDEX_SPACING_LINES+1
    bnez    $t2,.Lverify\@
     addiu  $t0,$t0,INDEX_SPACING_LINE_BYTES
    sw      $t7,IX_WRITEBACK_ERRORS($a1)
    sw      $t9,IX_INVALID_ERRORS($a1)
    .if \count
    move    $v0,$zero
.Lrestore\@:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .else
    jr      $ra
     move   $v0,$zero
    .endif
    /* .org fails if the position-independent program exceeds its view. */
    .org \name + INDEX_SPACING_RUNNER_BYTES
    .size \name,.-\name
    .endm

    runner accu_index_spacing_runner,0
    runner accu_index_spacing_fourth_runner,1
    runner accu_index_spacing_count_runner,0,1

    .section .text.accu_index_cp0_trial,"ax",@progbits
    .balign INDEX_SPACING_I_LINE
    .macro cp0_body name,reg,op,separated
    .balign INDEX_SPACING_I_LINE
\name:
    mfc0    $t0,$9
    mfc0    $t1,$9
    nop
    .rept IX_CP0_REPETITIONS
    mfc0    $t2,\reg
    .if \separated
    or      $zero,$zero,$zero
    or      $zero,$zero,$zero
    \op
    .else
    \op
    or      $zero,$zero,$zero
    or      $zero,$zero,$zero
    .endif
    .endr
    mfc0    $t4,$9
    mfc0    $t5,$9
    b       .Lcp0_save
     nop
    .endm

    .macro cause_consumer
    andi    $t3,$t2,INDEX_SPACING_CAUSE_IP2
    .endm

    .macro count_consumer
    subu    $t3,$t2,$t0
    .endm

    .globl accu_index_cp0_trial
    .ent accu_index_cp0_trial
accu_index_cp0_trial:
    /* Bit 0 selects the observed opening half. The other bits select
       the source register and consumer schedule. */
    la      $t0,accu_index_cp0_trial
    la      $t1,.Lcp0_end
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,INDEX_SPACING_I_LINE
    bne     $t0,$t1,1b
     nop
    mfc0    $t6,$13
    /* The unpadded path is 22 issue slots to the opening read. */
    mfc0    $t9,$9
    mfc0    $t0,$9
    nop
    nop
    subu    $t0,$t0,$t9
    xor     $t0,$t0,$a1
    andi    $t0,$t0,1
    sll     $t0,$t0,2
    la      $t7,.Lcp0_slide+4
    subu    $t7,$t7,$t0
    srl     $a1,$a1,1
    sll     $a1,$a1,3
    la      $t8,.Lcp0_dispatch
    addu    $t8,$t8,$a1
    jr      $t7
     nop
.Lcp0_slide:
    nop
    jr      $t8
     nop
.Lcp0_dispatch:
    b       .Lcause_adjacent
     nop
    b       .Lcount_adjacent
     nop
    b       .Lcause_separated
     nop
    b       .Lcount_separated
     nop

    cp0_body .Lcause_adjacent,$13,cause_consumer,0
    cp0_body .Lcount_adjacent,$9,count_consumer,0
    cp0_body .Lcause_separated,$13,cause_consumer,1
    cp0_body .Lcount_separated,$9,count_consumer,1

.Lcp0_save:
    mfc0    $t7,$13
    sw      $t0,IX_CP0_BEGIN($a0)
    sw      $t1,IX_CP0_BEGIN_NEXT($a0)
    sw      $t4,IX_CP0_END($a0)
    sw      $t5,IX_CP0_END_NEXT($a0)
    sw      $t2,IX_CP0_RAW($a0)
    sw      $t3,IX_CP0_VALUE($a0)
    sw      $t6,IX_CP0_CAUSE_BEFORE($a0)
    jr      $ra
     sw     $t7,IX_CP0_CAUSE_AFTER($a0)
    .balign INDEX_SPACING_I_LINE
.Lcp0_end:
    .end accu_index_cp0_trial

    /* Copied immediately after the fixed v6 runner in the publication
     * profile. The original IRQ, issue gate, CACHE and return stay put. */
    .section .text.accu64.after_timing.index_publication_hook,"ax",@progbits
    .balign INDEX_SPACING_I_LINE
    .globl accu_index_publication_hook
    .globl accu_index_publication_hook_end
    .globl accu_index_publication_resume
accu_index_publication_hook:
    lui     $t3,0xa404
    ori     $t4,$zero,1
    mfc0    $t7,$9
    sw      $t4,16($t3)
    sync
    mfc0    $t8,$9
    sw      $t7,IX_PUB_RELEASE_LO($a1)
    sw      $t8,IX_PUB_RELEASE_HI($a1)
    lw      $t4,IX_PUB_CLOCK($a1)
    bnez    $t4,.Lpublication_clock
     nop
accu_index_publication_resume:
    nop                             /* Patched to J back to the v6 epoch. */
    nop
.Lpublication_clock:
    /* Separate no-CACHE visits. Keep the raw VI interrupt pending, but
     * select only SP on IP2 before polling the programmed marker. */
    lui     $t3,0xa430
    ori     $t4,$zero,0x556
    sw      $t4,12($t3)
    sync
    sw      $t9,IX_EDGE_BEFORE($a1)
    sw      $v0,IX_EDGE_AFTER($a1)
    addiu   $t5,$t7,128
1:  mfc0    $t9,$9
    mfc0    $t4,$13
    andi    $t4,$t4,INDEX_SPACING_CAUSE_IP2
    beqz    $t4,2f
     subu   $t2,$t9,$t5
    bltz    $t2,1b
     nop
    b       4f
     move   $t2,$t9
2:  addiu   $t5,$t7,1600
3:  mfc0    $t2,$9
    mfc0    $t4,$13
    andi    $t1,$t4,INDEX_SPACING_CAUSE_IP2
    bnez    $t1,5f
     subu   $t1,$t2,$t5
    bltz    $t1,3b
     move   $t9,$t2
4:  move    $t4,$zero
5:  mfc0    $t2,$9
    sw      $t9,IX_PUB_LAST_CLEAR($a1)
    sw      $t2,IX_PUB_FIRST_SET($a1)
    sw      $t4,IX_PUB_CAUSE($a1)
    jr      $ra
     move   $v0,$zero
    .org accu_index_publication_hook + INDEX_PUBLICATION_HOOK_BYTES
accu_index_publication_hook_end:

    .section .text.accu64.after_timing.index_publication_rsp,"ax",@progbits
    .set noreorder
    .set noat
    .balign 4
    .globl accu_index_publication_rsp
    .globl accu_index_publication_rsp_offer
    .globl accu_index_publication_rsp_end
accu_index_publication_rsp:
    lw      $1,RSP_STARTUP_INPUT($zero)
    lw      $2,RSP_STARTUP_INPUT + 4($zero)
    lw      $4,RSP_STARTUP_INPUT + 8($zero)
    lw      $5,RSP_STARTUP_INPUT + 12($zero)
    ori     $3,$zero,RSP_STARTUP_DATA
    ori     $7,$zero,7
    mtc0    $3,$0
    mtc0    $1,$1
1:  addiu   $2,$2,-1
    bnez    $2,1b
     nop
    mtc0    $4,$4                    /* SIG0 immediately before RD_LEN. */
accu_index_publication_rsp_offer:
    mtc0    $7,$2
    mtc0    $5,$4                    /* SIG1 immediately after RD_LEN. */
2:  mfc0    $6,$6
    bnez    $6,2b
     nop
    break   0
accu_index_publication_rsp_end:
