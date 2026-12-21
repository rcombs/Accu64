#include "rdram_fixtures.h"
#include "rdp_fetch_program.h"
#include "rdp_startup.h"

    .set noreorder
    .set nomacro
    .macro fetch_prefill timed, warm_end, sp=0
    move    $v1,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,\timed-1b
    addiu   $t1,$ra,\warm_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    lui     $t0,0xa410
    lui     $t1,0xa430
    /* Fill the output D-cache lines before END, leaving the timed
       samples free of write-allocate misses. */
    lw      $zero,0($a3)
    lw      $zero,16($a3)
    lw      $zero,32($a3)
    lw      $zero,48($a3)
    lw      $zero,64($a3)
    lw      $zero,80($a3)
    lw      $zero,96($a3)
    lw      $zero,112($a3)
    .if \sp
    lw      $zero,128($a3)
    .endif
    b       \timed
     nop
    .endm

    .section .rodata.accu64.after_timing.rdp_fetch_opening,"a",@progbits
    .balign 32
    .globl accu_rdp_fetch_opening
    .type accu_rdp_fetch_opening,@object
accu_rdp_fetch_opening:
    /* a0: Count epoch, a1: relative END target, a2: END, a3: output.
       This leaf uses only its own lines from prefill through the last sample. */
    fetch_prefill .Ltimed,.Lwarm_end

    .macro wait_deadline
.Lwait\@:
    mfc0    $t2,$9
    subu    $t3,$t2,$a0
    sltu    $t4,$t3,$a1
    bnez    $t4,.Lwait\@
     nop
    .endm

    .macro sample offset, before=0, stamp_mi=0
    mfc0    $t2,$9
    .if \before
    lw      $t9,4($t0)          /* DPC_END before publication */
    .endif
    lw      $t7,8($t0)          /* DPC_CURRENT */
    mfc0    $t8,$9
    .if !\before
    lw      $t9,4($t0)          /* DPC_END */
    .endif
    lw      $v0,12($t0)         /* DPC_STATUS */
    .if \stamp_mi
    mfc0    $a1,$9
    .endif
    lw      $t3,8($t1)          /* MI_INTR */
    mfc0    $t4,$9
    subu    $t2,$t2,$a0
    subu    $t8,$t8,$a0
    subu    $t4,$t4,$a0
    .if \stamp_mi
    subu    $a1,$a1,$a0
    .endif
    sw      $t2,\offset+0($a3)
    sw      $t4,\offset+4($a3)
    sw      $t9,\offset+8($a3)
    sw      $t7,\offset+12($a3)
    sw      $v0,\offset+16($a3)
    sw      $t3,\offset+20($a3)
    sw      $t8,\offset+24($a3)
    .endm

    .balign 32
.Ltimed:
    addiu   $a1,$a1,-RDP_FETCH_PRE_OFFER
    wait_deadline
    sample  RDP_FETCH_FIRST_STAMP,1
    addiu   $a1,$a1,RDP_FETCH_PRE_OFFER
    wait_deadline
    mfc0    $t5,$9
    sw      $a2,4($t0)
    sync
    mfc0    $t6,$9
    sample  RDP_FETCH_FIRST_STAMP + RDP_FETCH_STAMP_BYTES
    subu    $t5,$t5,$a0
    subu    $t6,$t6,$a0
    sw      $t5,0($a3)
    sw      $t6,4($a3)

    addiu   $a2,$zero,RDP_FETCH_OPENING_SAMPLES
    addiu   $a1,$t5,RDP_FETCH_OPENING_STEP
.Lopening:
    wait_deadline
    sample  RDP_FETCH_FIRST_STAMP + 2 * RDP_FETCH_STAMP_BYTES
    addiu   $a2,$a2,-1
    addiu   $a1,$a1,RDP_FETCH_OPENING_STEP
    bnez    $a2,.Lopening
     addiu  $a3,$a3,RDP_FETCH_STAMP_BYTES

    jr      $v1
     move   $ra,$v1
    .balign 32
.Lwarm_end:
    .org accu_rdp_fetch_opening + ACCU_MATCHED_FETCH_CODE_BYTES
    .size accu_rdp_fetch_opening,.-accu_rdp_fetch_opening

    .section .rodata.accu64.after_timing.rdp_fetch_offer,"a",@progbits
    .balign 32
    .globl accu_rdp_fetch_offer
    .type accu_rdp_fetch_offer,@object
accu_rdp_fetch_offer:
    /* Warm before the scheduled SP snapshot. Refills during the gap from
       that snapshot to the pre-END DPC read can shift the cursor sample. */
    fetch_prefill .Loffer_timed,.Loffer_warm_end,1

    .balign 32
.Loffer_timed:
    addiu   $a1,$a1,-2 * RDP_FETCH_PRE_OFFER
    wait_deadline
    mfc0    $t2,$9
    lui     $t9,0xa400
    lw      $t7,RSP_STARTUP_SUM($t9)
    lui     $t9,0xa404
    lw      $v0,16($t9)
    lw      $t3,4($t9)
    lw      $t4,0($t9)
    lw      $t8,4($t9)
    mfc0    $t9,$9
    subu    $t2,$t2,$a0
    subu    $t9,$t9,$a0
    sw      $t2,RDP_FETCH_SP_PROGRESS+0($a3)
    sw      $t9,RDP_FETCH_SP_PROGRESS+4($a3)
    sw      $t7,RDP_FETCH_SP_PROGRESS+8($a3)
    sw      $v0,RDP_FETCH_SP_PROGRESS+12($a3)
    sw      $t4,RDP_FETCH_SP_PROGRESS+16($a3)
    sw      $t3,RDP_FETCH_SP_PROGRESS+20($a3)
    sw      $t8,RDP_FETCH_SP_PROGRESS+24($a3)

    addiu   $a1,$a1,RDP_FETCH_PRE_OFFER
    wait_deadline
    sample  RDP_FETCH_FIRST_STAMP,1
    addiu   $a1,$a1,RDP_FETCH_PRE_OFFER
    wait_deadline
    mfc0    $t5,$9
    sw      $a2,4($t0)
    sync
    mfc0    $t6,$9
    sample  RDP_FETCH_FIRST_STAMP + RDP_FETCH_STAMP_BYTES
    subu    $t5,$t5,$a0
    subu    $t6,$t6,$a0
    sw      $t5,0($a3)
    sw      $t6,4($a3)

    /* Keep both completion edges in registers. Seed them from the immediate
       post-END sample, then retain the last pending and first ready stamps. */
    bne     $t7,$a2,1f
     move   $t5,$t2
    lw      $t5,0($a3)
    b       2f
     move   $t6,$t8
1:  move    $t6,$zero
2:  andi    $t3,$t3,0x20
    beqz    $t3,3f
     move   $t7,$t2
    lw      $t7,0($a3)
    b       4f
     move   $t8,$t4
3:  move    $t8,$zero
4:  lui     $a1,(RDP_FETCH_END_LIMIT >> 16)
    ori     $a1,$a1,(RDP_FETCH_END_LIMIT & 0xffff)
    addu    $a1,$a1,$a0
    /* Keep the pending path straight through both reads and the deadline.
       The taken branches stamp the first ready observations off that path. */
.Lcompletion:
    bnez    $t6,.Lraw_dp
     mfc0   $t2,$9
    lw      $t3,8($t0)
    beql    $t3,$a2,.Lfetch_ready
     mfc0   $t6,$9
    subu    $t5,$t2,$a0
.Lraw_dp:
    bnez    $t8,.Lcompletion_check
     mfc0   $t2,$9
    lw      $t3,8($t1)
    andi    $t3,$t3,0x20
    bnezl   $t3,.Ldp_ready
     mfc0   $t8,$9
    subu    $t7,$t2,$a0
.Lcompletion_check:
    beqz    $t6,.Lcompletion_limit
     mfc0   $t2,$9
    bnez    $t8,.Lcompletion_done
     nop
.Lcompletion_limit:
    subu    $t2,$t2,$a1
    bltz    $t2,.Lcompletion
     nop
.Lcompletion_done:
    sw      $t5,RDP_FETCH_COMPLETION+0($a3)
    sw      $t6,RDP_FETCH_COMPLETION+4($a3)
    sw      $t7,RDP_FETCH_COMPLETION+8($a3)
    sw      $t8,RDP_FETCH_COMPLETION+12($a3)
    move    $t5,$t8
    sample  RDP_FETCH_FIRST_STAMP + 2 * RDP_FETCH_STAMP_BYTES,1
    beqz    $t5,.Lack_sample
     addiu  $t2,$zero,0x800
    sw      $t2,0($t1)
    sync
.Lack_sample:
    lw      $t2,8($t1)
    sw      $t2,RDP_FETCH_COMPLETION+16($a3)
    jr      $v1
     move   $ra,$v1
.Lfetch_ready:
    b       .Lraw_dp
     subu   $t6,$t6,$a0
.Ldp_ready:
    b       .Lcompletion_check
     subu   $t8,$t8,$a0
    .balign 32
.Loffer_warm_end:
    .org accu_rdp_fetch_offer + ACCU_MATCHED_FETCH_OFFER_CODE_BYTES
    .size accu_rdp_fetch_offer,.-accu_rdp_fetch_offer

    .section .rodata.accu64.after_timing.rdp_ring_offer,"a",@progbits
    .balign 32
    .globl accu_rdp_ring_offer
    .type accu_rdp_ring_offer,@object
accu_rdp_ring_offer:
    /* a0: epoch, a2: END, a3: output. START is already latched. */
    fetch_prefill .Lring_timed,.Lring_warm_end

    .balign 32
.Lring_timed:
    mfc0    $t5,$9
    sw      $a2,4($t0)
    sync
    mfc0    $t6,$9
    sample  RDP_FETCH_FIRST_STAMP + RDP_FETCH_STAMP_BYTES,0,1
    subu    $t5,$t5,$a0
    subu    $t6,$t6,$a0
    sw      $t5,0($a3)
    sw      $t6,4($a3)

    /* Retain the immediate CURRENT sample. If it is still in flight,
       finish its bracket after capturing the more tightly graded DP edge. */
    move    $t5,$t2
    bne     $t7,$a2,.Lring_seed_dp
     move   $t6,$zero
    lw      $t5,0($a3)
    move    $t6,$t8
.Lring_seed_dp:
    andi    $t3,$t3,0x20
    move    $t7,$a1
    move    $t8,$zero
    lui     $a1,(RDP_FETCH_END_LIMIT >> 16)
    beqz    $t3,.Lring_poll_dp
     ori    $a1,$a1,(RDP_FETCH_END_LIMIT & 0xffff)
    lw      $t7,0($a3)
    b       .Lring_current
     move   $t8,$t4
.Lring_poll_dp:
    mfc0    $t2,$9
    lw      $t3,8($t1)
    andi    $t3,$t3,0x20
    bnez    $t3,.Lring_dp_ready
     subu   $t4,$t2,$a0
    move    $t7,$t4
    sltu    $t3,$t4,$a1
    bnez    $t3,.Lring_poll_dp
     nop
    b       .Lring_done
     nop
.Lring_dp_ready:
    mfc0    $t8,$9
    subu    $t8,$t8,$a0
.Lring_current:
    bnez    $t6,.Lring_done
     nop
.Lring_poll_current:
    mfc0    $t2,$9
    lw      $t3,8($t0)
    beq     $t3,$a2,.Lring_current_ready
     subu   $t4,$t2,$a0
    move    $t5,$t4
    sltu    $t3,$t4,$a1
    bnez    $t3,.Lring_poll_current
     nop
    b       .Lring_done
     nop
.Lring_current_ready:
    mfc0    $t6,$9
    subu    $t6,$t6,$a0
.Lring_done:
    sw      $t5,RDP_FETCH_COMPLETION+0($a3)
    sw      $t6,RDP_FETCH_COMPLETION+4($a3)
    sw      $t7,RDP_FETCH_COMPLETION+8($a3)
    sw      $t8,RDP_FETCH_COMPLETION+12($a3)
    move    $t5,$t8
    sample  RDP_FETCH_FIRST_STAMP + 2 * RDP_FETCH_STAMP_BYTES,1
    beqz    $t5,.Lring_ack
     addiu  $t2,$zero,0x800
    sw      $t2,0($t1)
    sync
.Lring_ack:
    lw      $t2,8($t1)
    sw      $t2,RDP_FETCH_COMPLETION+16($a3)
    jr      $v1
     move   $ra,$v1
    .balign 32
.Lring_warm_end:
    .org accu_rdp_ring_offer + ACCU_MATCHED_FETCH_OFFER_CODE_BYTES
    .size accu_rdp_ring_offer,.-accu_rdp_ring_offer

    .section .rodata.accu64.after_timing.rdp_short_row_anchor,"a",@progbits
    .balign 32
    .globl accu_rdp_short_row_anchor
    .type accu_rdp_short_row_anchor,@object
accu_rdp_short_row_anchor:
    /* a0: epoch, a1: offer age, a2: END, a3: two Count stamps followed
       by before/after samples. Retain the pre-END sample in registers
       while waiting so its writeback cannot postpone the offer. */
    addiu   $sp,$sp,-16
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    fetch_prefill .Lrow_timed,.Lrow_warm_end

    .balign 32
.Lrow_timed:
    addiu   $a1,$a1,-RDP_FETCH_PRE_OFFER
    wait_deadline
    mfc0    $t5,$9
    lw      $t6,4($t0)
    lw      $t7,8($t0)
    lw      $t8,12($t0)
    lw      $t9,8($t1)
    mfc0    $v0,$9
    addiu   $a1,$a1,RDP_FETCH_PRE_OFFER
    wait_deadline
    mfc0    $t2,$9
    sw      $a2,4($t0)
    sync
    mfc0    $t3,$9

    mfc0    $t4,$9
    lw      $a1,4($t0)
    lw      $a2,8($t0)
    lw      $s0,12($t0)
    lw      $s1,8($t1)
    mfc0    $ra,$9
    subu    $t2,$t2,$a0
    subu    $t3,$t3,$a0
    subu    $t5,$t5,$a0
    subu    $v0,$v0,$a0
    subu    $t4,$t4,$a0
    subu    $ra,$ra,$a0
    sw      $t2,0($a3)
    sw      $t3,4($a3)
    sw      $t5,8($a3)
    sw      $v0,12($a3)
    sw      $t6,16($a3)
    sw      $t7,20($a3)
    sw      $t8,24($a3)
    sw      $t9,28($a3)
    sw      $t4,32($a3)
    sw      $ra,36($a3)
    sw      $a1,40($a3)
    sw      $a2,44($a3)
    sw      $s0,48($a3)
    sw      $s1,52($a3)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    move    $ra,$v1
    jr      $v1
     addiu  $sp,$sp,16
    .balign 32
.Lrow_warm_end:
    .org accu_rdp_short_row_anchor + ACCU_MATCHED_FETCH_CODE_BYTES
    .size accu_rdp_short_row_anchor,.-accu_rdp_short_row_anchor

    .section .rodata.accu64.after_timing.rdp_fetch_release,"a",@progbits
    .balign 32
    .globl accu_fetch_release
accu_fetch_release:
    move    $v1,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,.Lrelease-1b
    addiu   $t1,$ra,.Lrelease_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    .balign 32
.Lrelease:
    lui     $t0,0xa440
    lui     $t1,0xa404
    lui     $t2,0xa410
    mfc0    $t3,$9
    lui     $t4,0x20
    addu    $t3,$t3,$t4
    addiu   $t4,$zero,190
.Lline:
    lw      $t5,16($t0)
    mfc0    $t6,$9
    andi    $t5,$t5,0x3fe
    beq     $t5,$t4,.Lseen
     subu   $t7,$t6,$t3
    bltz    $t7,.Lline
     nop
    jr      $v1
     move   $v0,$zero
.Lseen:
    addiu   $t5,$zero,192
    bne     $t4,$t5,.Lline
     move   $t4,$t5
    sw      $a0,0($t2)
    sync
    addiu   $t6,$t6,128
.Lrelease_gate:
    mfc0    $v0,$9
    subu    $t7,$v0,$t6
    bltz    $t7,.Lrelease_gate
     nop
    lw      $t5,16($t0)
    mfc0    $t6,$9
    sw      $a1,16($t1)
    sync
    mfc0    $t7,$9
    subu    $t6,$t6,$v0
    subu    $t7,$t7,$v0
    sw      $t5,0($a2)
    sw      $t6,0($a3)
    jr      $v1
     sw     $t7,4($a3)
    .balign 32
.Lrelease_end:
    .org accu_fetch_release+256
