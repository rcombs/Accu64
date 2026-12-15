#include "rdram_grant_order.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.3.rdram_grant_cpu,"a",@progbits
    .balign 32
    .globl accu_grant_cpu, accu_grant_cpu_end
accu_grant_cpu:
    addiu   $sp,$sp,-64
    sd      $16,0($sp)
    sd      $17,8($sp)
    sd      $18,16($sp)
    sd      $19,24($sp)
    sd      $20,32($sp)
    sd      $21,40($sp)
    sd      $22,48($sp)
    sd      $23,56($sp)
1:
    cache   0x14,0($6)
    addiu   $6,$6,32
    sltu    $2,$6,$7
    bnez    $2,1b
     nop
    lw      $8,PGO_PLAN_ACTION($4)
    lw      $9,PGO_PLAN_TARGET($4)
    lw      $10,PGO_PLAN_VALUE($4)
    lw      $11,PGO_PLAN_AGE($4)
    lw      $12,PGO_PLAN_TAP($4)
    lw      $13,PGO_PLAN_TAP_AGE($4)
    lw      $14,PGO_PLAN_BLOCK($4)
    lw      $15,PGO_PLAN_PRIME($4)
    lw      $27,PGO_PLAN_VICTIM($4)
    move    $26,$zero
    beqz    $27,.Lprime
     move   $7,$zero
    lw      $7,PGO_PLAN_DIRTY($4)
    cache   0x15,0($9)
    lw      $2,0($27)
    beqz    $7,.Ltag_before
     nop
    sw      $7,0($27)
.Ltag_before:
    cache   0x05,0($27)
    nop
    nop
    nop
    mfc0    $26,$28
    lui     $7,0x2000
    or      $7,$7,$27
    lw      $7,0($7)                  /* The cached store must leave old backing before the staggered read. */
.Lprime:
    lui     $24,0xa404
    ori     $25,$zero,0x012d           /* Release HALT, clear BROKE and SSTEP, enable BREAK IRQ. */
    lw      $15,0($15)                 /* Last deliberate RDRAM access before launch. */
    xori    $15,$15,PGO_CONSUME
    mfc0    $16,$9
    move    $17,$zero
    beqz    $14,2f
     move   $18,$zero
    mfc0    $17,$9
    sw      $14,8($24)
    sync
    mfc0    $18,$9
2:
    mfc0    $19,$9
    sw      $25,16($24)
    sync
    mfc0    $20,$9
3:
    mfc0    $2,$9
    subu    $2,$2,$20
    sltu    $2,$2,$11
    bnez    $2,3b
     nop
    ori     $2,$zero,PGO_LOAD
    beq     $8,$2,4f
     nop
    ori     $2,$zero,PGO_END
    beq     $8,$2,5f
     nop
    mfc0    $3,$13
    mfc0    $21,$9
    or      $2,$10,$zero
    xori    $23,$2,PGO_CONSUME
    b       6f
     mfc0   $22,$9
    .balign 32
4:
    mfc0    $3,$13
    mfc0    $21,$9
    lw      $2,0($9)
    xori    $23,$2,PGO_CONSUME
    b       6f
     mfc0   $22,$9
    .balign 32
5:
    mfc0    $3,$13
    mfc0    $21,$9
    sw      $10,0($9)
    sync
    move    $23,$10
    mfc0    $22,$9
6:
    mfc0    $14,$13
    move    $4,$zero
    move    $6,$zero
    beqz    $12,9f
     nop
7:
    mfc0    $2,$9
    subu    $2,$2,$20
    sltu    $2,$2,$13
    bnez    $2,7b
     nop
    b       8f
     nop
    .balign 32
8:
    mfc0    $4,$9
    lw      $7,0($12)
    or      $7,$7,$zero
    mfc0    $6,$9
9:
    beqz    $27,.Lsave
     nop
    /* Cache visits leave the optional MMIO read slot dry. Record tags in
       those unoccupied fields before any writes to the result packet. */
    cache   0x05,0($27)
    nop
    nop
    nop
    move    $4,$26
    mfc0    $6,$28
.Lsave:
    sw      $16,PGO_CLOCK_EPOCH($5)
    sw      $17,PGO_CLOCK_BLOCK_LO($5)
    sw      $18,PGO_CLOCK_BLOCK_HI($5)
    sw      $19,PGO_CLOCK_RELEASE_LO($5)
    sw      $20,PGO_CLOCK_RELEASE_HI($5)
    sw      $21,PGO_CLOCK_ISSUE_LO($5)
    sw      $22,PGO_CLOCK_ISSUE_HI($5)
    sw      $23,PGO_CLOCK_PEER_VALUE($5)
    sw      $4,PGO_CLOCK_TAP_LO($5)
    sw      $6,PGO_CLOCK_TAP_HI($5)
    sw      $7,PGO_CLOCK_TAP_VALUE($5)
    sw      $15,PGO_CLOCK_PRIME_VALUE($5)
    sw      $3,PGO_CLOCK_CAUSE_BEFORE($5)
    sw      $14,PGO_CLOCK_CAUSE_AFTER($5)
    ld      $16,0($sp)
    ld      $17,8($sp)
    ld      $18,16($sp)
    ld      $19,24($sp)
    ld      $20,32($sp)
    ld      $21,40($sp)
    ld      $22,48($sp)
    ld      $23,56($sp)
    jr      $ra
     addiu  $sp,$sp,64
accu_grant_cpu_end:

    .section .rodata.accu64.after_scopes.final.3.rdram_grant_rsp,"a",@progbits
    .balign 8
    .globl accu_grant_rsp, accu_grant_rsp_end, accu_grant_rsp_offer, accu_grant_rsp_read
    .globl accu_grant_rsp_before, accu_grant_rsp_after
accu_grant_rsp:
    lw      $1,PGO_SP_SOURCE($zero)
    lw      $2,PGO_SP_LEN($zero)
    lw      $3,PGO_SP_TAP_DELAY($zero)
    lw      $4,PGO_SP_DEST($zero)
    ori     $5,$zero,0x0400            /* SET_SIG0 before the descriptor. */
    ori     $6,$zero,0x1000            /* SET_SIG1 after the descriptor. */
    ori     $7,$zero,0x4000            /* SET_SIG2 after the local tap slot. */
    ori     $12,$zero,0x10            /* SET_INTR for a local CPU/SP comparison. */
    or      $13,$zero,$zero
    or      $14,$zero,$zero
    .rept PGO_RSP_WAIT
    nop
    .endr
    mtc0    $4,$0
    mtc0    $1,$1
    mtc0    $5,$4
accu_grant_rsp_offer:
    mtc0    $2,$2                    /* Patched to NOP for the SP-off sham. */
    mtc0    $6,$4
    mfc0    $9,$4                    /* An independent internal BUSY/FULL witness. */
1:
    addiu   $3,$3,-1
    bnez    $3,1b
     nop
accu_grant_rsp_before:
    nop                              /* Patch only one of the two observer pairs. */
    nop
accu_grant_rsp_read:
    or      $8,$zero,$zero            /* Patched to one DMEM LW on local-tap visits. */
accu_grant_rsp_after:
    nop
    nop
    mtc0    $7,$4
    ori     $10,$zero,4096
2:
    mfc0    $11,$6
    beqz    $11,3f
     addiu  $10,$10,-1
    bnez    $10,2b
     nop
3:
    sw      $8,PGO_SP_RESULT($zero)
    sw      $9,PGO_SP_QUEUE($zero)
    sw      $13,PGO_SP_PEER($zero)
    sw      $14,PGO_SP_PEER_END($zero)
    break   0
accu_grant_rsp_end:
    .set pop

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.4.rdram_first_grant_cpu,"a",@progbits
    .balign 32
    .globl accu_first_cpu, accu_first_cpu_end, accu_first_cpu_owner_offer, accu_first_cpu_tap_base
    .globl accu_first_cpu_tap_read, accu_first_cpu_post_hook, accu_first_cpu_return_hook
    .globl accu_first_cpu_post, accu_first_cpu_post_return, accu_first_cpu_post_end
accu_first_cpu:
    addiu   $sp,$sp,-64
    sd      $16,0($sp)
    sd      $17,8($sp)
    sd      $18,16($sp)
    sd      $19,24($sp)
    sd      $20,32($sp)
    sd      $21,40($sp)
    sd      $22,48($sp)
    sd      $23,56($sp)
1:
    cache   0x14,0($6)
    addiu   $6,$6,32
    sltu    $2,$6,$7
    bnez    $2,1b
     nop
    lw      $8,PGO_PLAN_ACTION($4)
    lw      $10,PGO_PLAN_VALUE($4)
    lw      $11,PGO_PLAN_AGE($4)
    lw      $12,PGO_PLAN_TAP($4)
    lw      $13,PGO_PLAN_TAP_AGE($4)
    lw      $14,PGO_PLAN_BLOCK($4)
    lw      $15,PGO_PLAN_PRIME($4)
    lui     $24,0xa404
    lui     $9,0xa410
    ori     $25,$zero,0x012d
    lw      $15,0($15)
    xori    $15,$15,PGO_CONSUME
    mfc0    $16,$9
    mfc0    $17,$9
accu_first_cpu_owner_offer:
    sw      $14,8($24)
    sync
    mfc0    $18,$9
    mfc0    $19,$9
    sw      $25,16($24)
    sync
    mfc0    $20,$9
    bltz    $13,17f                   /* Launch scope has no timed END or MMIO tap. */
     mfc0   $3,$13
2:
    mfc0    $2,$9
    subu    $2,$2,$20
    sltu    $2,$2,$11
    bnez    $2,2b
     nop
    beqz    $8,3f
     nop
    b       4f
     nop
    .balign 32
3:
    mfc0    $21,$9
    or      $23,$10,$zero
    nop
    mfc0    $22,$9
    b       5f
     nop
    .balign 32
4:
    mfc0    $21,$9
    sw      $10,4($9)
    sync
    mfc0    $22,$9
    or      $23,$10,$zero
5:
    move    $4,$zero
    move    $6,$zero
    beqz    $12,8f
     move   $7,$zero
6:
    mfc0    $2,$9
accu_first_cpu_tap_base:
    subu    $2,$2,$20
    sltu    $2,$2,$13
    bnez    $2,6b
     nop
    b       7f
     nop
    .balign 32
7:
    mfc0    $4,$9
accu_first_cpu_tap_read:
    lw      $7,0($12)
    or      $7,$7,$zero
    mfc0    $6,$9
8:
accu_first_cpu_post_hook:
    move    $26,$19                  /* Last Count with IP2 clear, then first set. */
    move    $27,$zero
9:
.Lfirst_poll_cause:
    mfc0    $2,$9
    subu    $3,$2,$20
    sltiu   $3,$3,PGO_FIRST_PARK
    beqz    $3,11f
     nop
    mfc0    $3,$13
    andi    $3,$3,0x400
    bnez    $3,14f
     nop
    b       9b
     move   $26,$2
14:
    mfc0    $27,$9
10:
    mfc0    $2,$9
    subu    $2,$2,$20
    sltiu   $2,$2,PGO_FIRST_PARK
    bnez    $2,10b
     nop
    b       11f
     nop
17:
    move    $21,$20
    move    $22,$20
    move    $23,$10
    move    $4,$zero
    move    $6,$zero
    move    $7,$zero
    andi    $3,$3,0x400
    beqz    $3,8b
     move   $26,$19
    b       10b
     mfc0   $27,$9
11:
    sw      $16,PGO_CLOCK_EPOCH($5)
    sw      $17,PGO_CLOCK_BLOCK_LO($5)
    sw      $18,PGO_CLOCK_BLOCK_HI($5)
    sw      $19,PGO_CLOCK_RELEASE_LO($5)
    sw      $20,PGO_CLOCK_RELEASE_HI($5)
    sw      $21,PGO_CLOCK_ISSUE_LO($5)
    sw      $22,PGO_CLOCK_ISSUE_HI($5)
    sw      $23,PGO_CLOCK_PEER_VALUE($5)
    sw      $4,PGO_CLOCK_TAP_LO($5)
    sw      $6,PGO_CLOCK_TAP_HI($5)
    sw      $7,PGO_CLOCK_TAP_VALUE($5)
    sw      $15,PGO_CLOCK_PRIME_VALUE($5)
    sw      $26,PGO_CLOCK_CAUSE_BEFORE($5)
    sw      $27,PGO_CLOCK_CAUSE_AFTER($5)
    ld      $16,0($sp)
    ld      $17,8($sp)
    ld      $18,16($sp)
    ld      $19,24($sp)
    ld      $20,32($sp)
    ld      $21,40($sp)
    ld      $22,48($sp)
    ld      $23,56($sp)
accu_first_cpu_return_hook:
    jr      $ra
     addiu  $sp,$sp,64
accu_first_cpu_end:
accu_first_cpu_post:
    mfc0    $8,$9
    lw      $23,16($24)
    mfc0    $9,$9
    b       .Lfirst_poll_cause
     move   $26,$19
accu_first_cpu_post_return:
    sw      $8,PGO_CLOCK_BYTES($5)
    sw      $9,PGO_CLOCK_BYTES+4($5)
    jr      $ra
     nop
accu_first_cpu_post_end:

    .section .rodata.accu64.after_scopes.final.4.rdram_first_grant_rsp,"a",@progbits
    .balign 8
    .globl accu_first_rsp, accu_first_rsp_end, accu_first_rsp_offer
    .globl accu_first_rsp_before, accu_first_rsp_read, accu_first_rsp_after, accu_first_rsp_marker, accu_first_rsp_drain
accu_first_rsp:
    lw      $1,PGO_SP_SOURCE($zero)
    lw      $2,PGO_SP_LEN($zero)
    lw      $3,PGO_SP_TAP_DELAY($zero) /* Byte offset to the selected NOP entry. */
    lw      $4,PGO_SP_DEST($zero)
    ori     $5,$zero,0x0400
    ori     $6,$zero,0x1000
    ori     $7,$zero,0x4000
    ori     $12,$zero,0x10
    or      $13,$zero,$zero
    or      $14,$zero,$zero
    .rept PGO_RSP_WAIT
    nop
    .endr
    mtc0    $4,$0
    mtc0    $1,$1
    mtc0    $5,$4
accu_first_rsp_offer:
    mtc0    $2,$2
    mtc0    $6,$4
    mfc0    $9,$4
    jr      $3
     nop
    .rept PGO_FIRST_LOCAL_SLOTS
    nop
    .endr
accu_first_rsp_before:
    nop
    nop
accu_first_rsp_read:
    or      $8,$zero,$zero
accu_first_rsp_after:
    nop
    nop
    mtc0    $7,$4
accu_first_rsp_marker:
    nop                              /* Optional IP2 marker after the read. */
    .rept 352
    nop
    .endr
accu_first_rsp_drain:
    ori     $10,$zero,4096
12:
    mfc0    $11,$6
    beqz    $11,13f
     addiu  $10,$10,-1
    bnez    $10,12b
     nop
13:
    sw      $8,PGO_SP_RESULT($zero)
    sw      $9,PGO_SP_QUEUE($zero)
    sw      $13,PGO_SP_PEER($zero)
    sw      $14,PGO_SP_PEER_END($zero)
    break   0
accu_first_rsp_end:
    .section .rodata.accu64.after_scopes.final.4.rdram_first_launch_rsp,"a",@progbits
    .balign 8
    .globl accu_first_launch_rsp, accu_first_launch_rsp_marker, accu_first_launch_rsp_end
    .globl accu_first_launch_rsp_slots, accu_first_launch_rsp_result
accu_first_launch_rsp:
    ori     $12,$zero,0x10
    ori     $7,$zero,0x5400
    break   0
    nop
accu_first_launch_rsp_marker:
    mtc0    $12,$4                    /* First instruction after the measured release. */
accu_first_launch_rsp_slots:
    .rept PGO_LAUNCH_LOCAL_SLOTS
    nop
    .endr
    mtc0    $7,$4
    ori     $10,$zero,4096
15:
    mfc0    $11,$6
    beqz    $11,16f
     addiu  $10,$10,-1
    bnez    $10,15b
     nop
16:
accu_first_launch_rsp_result:
    sw      $zero,PGO_SP_RESULT($zero)
    sw      $zero,PGO_SP_QUEUE($zero)
    sw      $zero,PGO_SP_PEER($zero)
    sw      $zero,PGO_SP_PEER_END($zero)
    break   0
accu_first_launch_rsp_end:
    .set pop

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.6.rdram_post_grant_cpu,"a",@progbits
    .balign 32
    .globl accu_row_cpu, accu_row_cpu_end, accu_row_cpu_load
    .globl accu_row_inc_dispatch, accu_row_inc_save_site
    .globl accu_row_inc_worker, accu_row_inc_save, accu_row_inc_end
    .globl accu_row_inc_poll_hook, accu_row_inc_poll
    .globl accu_row_inc_old_end, accu_row_inc_gate
accu_row_cpu:
    addiu   $sp,$sp,-80
    sd      $16,0($sp)
    sd      $17,8($sp)
    sd      $18,16($sp)
    sd      $19,24($sp)
    sd      $20,32($sp)
    sd      $21,40($sp)
    sd      $22,48($sp)
    sd      $23,56($sp)
    sd      $30,64($sp)
    sd      $ra,72($sp)
1:
    cache   0x14,0($6)
    addiu   $6,$6,32
    sltu    $2,$6,$7
    bnez    $2,1b
     nop
    lw      $16,RHG_PLAN_MODE($4)
    lw      $17,RHG_PLAN_END($4)
    lw      $18,RHG_PLAN_TARGET($4)
    lw      $19,RHG_PLAN_PRIME($4)
    lw      $20,RHG_PLAN_AGE($4)
    lw      $21,RHG_PLAN_RETOUCH($4)
    lui     $6,0xa404
    lui     $7,0xa410
    ori     $24,$zero,0x012d
    move    $9,$zero                /* SP release and terminal observation. */
    move    $10,$zero
    move    $11,$zero               /* DPC END offer and terminal observation. */
    move    $12,$zero
    move    $13,$zero
    move    $14,$zero
    move    $15,$zero
    move    $22,$zero
    move    $23,$zero
    move    $25,$zero
    move    $27,$zero
    move    $30,$zero
    lw      $26,0($19)
    xori    $26,$26,PGO_CONSUME
    lw      $19,RHG_PLAN_CHECKPOINT($4)
    mfc0    $8,$9
    sltiu   $2,$16,RHG_PENDING_DP
accu_row_inc_dispatch:
    beqz    $2,.Lrow_concurrent
     nop
    ori     $2,$zero,RHG_SP_DP
    beq     $16,$2,.Lrow_sp_first
     nop
    ori     $2,$zero,RHG_DP_SP
    beq     $16,$2,.Lrow_dp_first
     nop
    bal     .Lrow_checkpoint
     nop
    beqz    $16,.Lrow_second_sp
     ori    $2,$zero,RHG_DP_ONLY
    beq     $16,$2,.Lrow_second_dp
     nop
    /* Distinct CPU-only positive controls, with the deliberate last access
       on the same axis as the last device offer. */
    mfc0    $30,$9
    lw      $2,0($21)
    xori    $21,$2,PGO_CONSUME
    b       .Lrow_wait_demand
     nop
.Lrow_sp_first:
    bal     .Lrow_offer_sp
     nop
    bnez    $27,.Lrow_save
     nop
    bal     .Lrow_checkpoint
     nop
.Lrow_second_dp:
    bal     .Lrow_offer_dp
     nop
    b       .Lrow_wait_demand
     nop
.Lrow_dp_first:
    bal     .Lrow_offer_dp
     nop
    bnez    $27,.Lrow_save
     nop
    bal     .Lrow_checkpoint
     nop
.Lrow_second_sp:
    bal     .Lrow_offer_sp
     nop
    b       .Lrow_wait_demand
     nop
.Lrow_concurrent:
    ori     $2,$zero,PGO_OWNER_LONG_BYTES-1
    mfc0    $30,$9
    sw      $2,8($6)
    sync
    mfc0    $9,$9
    sw      $24,16($6)
    sync
10:
    mfc0    $2,$9
    subu    $2,$2,$9
    sltu    $3,$2,$19
    bnez    $3,10b
     nop
    bal     .Lrow_offer_dp
     nop
    bnez    $27,.Lrow_save
     nop
    bal     .Lrow_wait_sp
     nop
.Lrow_wait_demand:
    bnez    $27,.Lrow_save          /* An unsettled descriptor never reaches the demand. */
     nop
2:
    mfc0    $2,$9
    subu    $2,$2,$8
    sltu    $3,$2,$20
    bnez    $3,2b
     nop
    b       accu_row_cpu_load
     nop
    .balign 32
accu_row_cpu_load:
    mfc0    $22,$9
    lw      $2,0($18)
    xori    $25,$2,PGO_CONSUME
    mfc0    $23,$9
    b       .Lrow_save
     nop
    .balign 32
.Lrow_checkpoint:
    mfc0    $2,$9
    subu    $2,$2,$8
    sltu    $3,$2,$19
    bnez    $3,.Lrow_checkpoint
     nop
    jr      $ra
     nop
.Lrow_offer_sp:
    mfc0    $9,$9
    sw      $24,16($6)
    sync
.Lrow_wait_sp:
3:
    lw      $14,16($6)
    mfc0    $10,$9
    andi    $3,$14,0x10d           /* SIG1, HALT, BUSY and FULL. */
    ori     $2,$zero,0x101
    beq     $3,$2,4f
     subu   $2,$10,$8
    sltiu   $3,$2,RHG_DEADLINE
    bnez    $3,3b
     nop
    ori     $27,$27,1
4:
    jr      $ra
     nop
.Lrow_offer_dp:
    mfc0    $11,$9
    sw      $17,4($7)
    sync
5:
    lw      $13,8($7)
    lw      $15,12($7)
    mfc0    $12,$9
    bne     $13,$17,6f
     andi   $3,$15,0x740
    beqz    $3,7f
     nop
6:
    subu    $2,$12,$8
    sltiu   $3,$2,RHG_DEADLINE
    bnez    $3,5b
     nop
    ori     $27,$27,2
7:
    jr      $ra
     nop
.Lrow_save:
accu_row_inc_save_site:
    sw      $8,0($5)
.Lrow_save_rest:
    sw      $9,4($5)
    sw      $10,8($5)
    sw      $11,12($5)
    sw      $12,16($5)
    sw      $13,20($5)
    sw      $14,24($5)
    sw      $15,28($5)
    sw      $22,32($5)
    sw      $23,36($5)
    sw      $25,40($5)
    sw      $26,44($5)
    sw      $27,48($5)
    sw      $30,52($5)
    sw      $21,56($5)
    sw      $19,60($5)
    ld      $16,0($sp)
    ld      $17,8($sp)
    ld      $18,16($sp)
    ld      $19,24($sp)
    ld      $20,32($sp)
    ld      $21,40($sp)
    ld      $22,48($sp)
    ld      $23,56($sp)
    ld      $30,64($sp)
    ld      $ra,72($sp)
    jr      $ra
     addiu  $sp,$sp,80
accu_row_cpu_end:

/* Only the incumbent selector patches the two entry branches. The demand
   stamp, dependent LW, consume and close stay at the calibrated addresses. */
accu_row_inc_worker:
    lw      $16,INC_PLAN_OWNER($4)
    lw      $21,INC_PLAN_OWNER_END($4)
    lw      $4,INC_PLAN_NEXT($4)
    ori     $2,$zero,PGO_OWNER_LONG_BYTES-1
    mfc0    $30,$9
    beqz    $16,1f
     nop
    sw      $2,8($6)
accu_row_inc_old_end:
1:
    sw      $21,4($7)                /* Empty END for an SP incumbent or sham. */
    sync
    mfc0    $21,$9
    mfc0    $9,$9
    sw      $24,16($6)
    sync
accu_row_inc_gate:
    addu    $19,$19,$8
2:
    mfc0    $2,$9
    subu    $2,$2,$19
    bltz    $2,2b
     nop
    sw      $4,0($7)
    sync
    mfc0    $11,$9
    sw      $17,4($7)
    sync
    mfc0    $1,$9
accu_row_inc_poll_hook:
    move    $4,$11                  /* DPC offer opens the first possible bracket. */
    move    $24,$9                  /* Left-censored SP completion lower bound. */
    /* Only cached instructions and device MMIO until the dependent LW.
       The two positive observations have independent Count brackets. */
accu_row_inc_poll:
3:
    bnez    $12,6f
     nop
    mfc0    $2,$9
    lw      $13,8($7)
    lw      $15,12($7)
    mfc0    $3,$9
    bne     $13,$17,5f
     nop
    andi    $16,$15,0x740
    bnez    $16,5f
     nop
    b       6f
     move   $12,$3
5:
    move    $4,$2
6:
    bnez    $10,9f
     nop
    mfc0    $2,$9
    lw      $14,16($6)
    mfc0    $3,$9
    andi    $16,$14,0x10d
    xori    $16,$16,0x101
    bnez    $16,8f
     nop
    b       9f
     move   $10,$3
8:
    move    $24,$2
9:
    sltu    $2,$zero,$10
    sltu    $3,$zero,$12
    and     $2,$2,$3
    bnez    $2,.Lrow_wait_demand
     nop
    mfc0    $2,$9
    subu    $2,$2,$8
    sltiu   $2,$2,RHG_DEADLINE
    bnez    $2,3b
     nop
    b       .Lrow_save
     ori    $27,$zero,3
accu_row_inc_save:
    sw      $1,64($5)
    sw      $4,68($5)
    sw      $24,72($5)
    b       .Lrow_save_rest
     sw     $8,0($5)
    .balign 32
accu_row_inc_end:

    .section .rodata.accu64.after_scopes.final.6.rdram_post_grant_rsp,"a",@progbits
    .balign 8
    .globl accu_row_rsp, accu_row_rsp_end, accu_row_rsp_offer
accu_row_rsp:
    lw      $1,PGO_SP_SOURCE($zero)
    ori     $2,$zero,7
    ori     $3,$zero,PGO_SP_DATA
    ori     $4,$zero,0x1000
    mtc0    $3,$0
    mtc0    $1,$1
accu_row_rsp_offer:
    mtc0    $2,$2
    mtc0    $4,$4
    ori     $5,$zero,4096
8:
    mfc0    $6,$6
    beqz    $6,9f
     addiu  $5,$5,-1
    bnez    $5,8b
     nop
9:
    break   0
    nop
accu_row_rsp_end:
    .set pop

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.8.rdram_dpc_publication,"a",@progbits
    .balign 32
    .globl accu_dip_extra, accu_dip_extra_end, accu_dip_enter_owner
    .globl accu_dip_tap, accu_dip_access, accu_dip_enter_poll
/* Installed after the INC1 image. These two branch destinations and the
   access opcode are selected before the worker warms its instruction lines. */
accu_dip_extra:
    lw      $10,DIP_PLAN_TAP_ADDR($4)
    lw      $12,DIP_PLAN_TAP_AGE($4)
    lw      $22,DIP_PLAN_TAP_WORD($4)
accu_dip_enter_owner:
    b       .
     nop
accu_dip_tap:
    move    $4,$11
    addu    $12,$12,$8
1:
    mfc0    $2,$9
    subu    $2,$2,$12
    bltz    $2,1b
     nop
    mfc0    $16,$9
accu_dip_access:
    lw      $22,0($10)
    sync
    mfc0    $23,$9
    sw      $16,DIP_CLOCK_TAP($5)
    sw      $23,DIP_CLOCK_TAP+4($5)
    sw      $22,DIP_CLOCK_TAP+8($5)
    move    $10,$zero
    move    $12,$zero
accu_dip_enter_poll:
    b       .
     nop
    .balign 32
accu_dip_extra_end:
    .set pop

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.9.rdram_dpc_crossover,"a",@progbits
    .balign 32
    .globl accu_cross_extra, accu_cross_extra_end, accu_cross_return_owner
    .globl accu_cross_schedule, accu_cross_access, accu_cross_start, accu_cross_end
    .globl accu_cross_return_poll
    .globl accu_cross_tap_sync, accu_cross_tap_close
    .globl accu_cross_order, accu_cross_offer_wait, accu_cross_offer_stamp, accu_cross_save
/* The relocated INC1 prefix still performs the same owner offer and HALT
   release. Only the gate scheduler and its explicit one-shot slot change. */
accu_cross_extra:
    lw      $10,DIP_PLAN_TAP_ADDR($4)
    lw      $12,DIP_PLAN_TAP_AGE($4)
    lw      $22,DIP_PLAN_TAP_WORD($4)
    mfc0    $8,$9
accu_cross_return_owner:
    b       .
     nop

accu_cross_schedule:
    move    $14,$2                   /* Clock in the gate hook's delay slot. */
    addu    $12,$12,$8
    addu    $19,$19,$8
    subu    $2,$12,$19
accu_cross_order:
    bgez    $2,.Lcross_first_offer
     nop
    bal     .Lcross_tap
     nop
    bal     .Lcross_offer
     nop
    b       .Lcross_save
     nop
.Lcross_first_offer:
    bal     .Lcross_offer
     nop
    bal     .Lcross_tap
     nop
.Lcross_save:
accu_cross_save:
    sw      $16,DIP_CLOCK_TAP($5)
    sw      $23,DIP_CLOCK_TAP+4($5)
    sw      $22,DIP_CLOCK_TAP+8($5)
    sw      $25,DIP_CROSS_START($5)
    sw      $13,DIP_CROSS_START+4($5)
    sw      $14,DIP_CROSS_RELEASE_HI($5)
    move    $4,$11
    move    $24,$9
    move    $10,$zero
    move    $12,$zero
accu_cross_return_poll:
    b       .
     nop

.Lcross_tap:
1:
    mfc0    $2,$9
    subu    $2,$2,$12
    bltz    $2,1b
     nop
    mfc0    $16,$9
accu_cross_access:
    lw      $22,0($10)
accu_cross_tap_sync:
    sync
accu_cross_tap_close:
    mfc0    $23,$9
    jr      $ra
     nop

.Lcross_offer:
accu_cross_offer_wait:
2:
    mfc0    $2,$9
    subu    $2,$2,$19
    bltz    $2,2b
     nop
accu_cross_offer_stamp:
    mfc0    $25,$9
accu_cross_start:
    sw      $4,0($7)
    sync
    mfc0    $13,$9
    mfc0    $11,$9
accu_cross_end:
    sw      $17,4($7)
    sync
    mfc0    $1,$9
    jr      $ra
     nop
    .balign 32
accu_cross_extra_end:
    .set pop


    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.18.rdram_sp_empty_end,"a",@progbits
    .balign 32
    .globl accu_empty_drain, accu_empty_drain_end, accu_empty_drain_return, accu_empty_drain_abort
accu_empty_drain:
    /* Only reached after the CPU tap. At the original gate, drain any
       pending START at the old empty endpoint before offering new work. */
1:
    mfc0    $2,$9
    subu    $2,$2,$19
    bltz    $2,1b
     nop
    lui     $13,(ES_DPC_OWNER >> 16)
    ori     $13,$13,(ES_DPC_OWNER & 0xffff)
    mfc0    $2,$9
    sw      $13,4($7)
    sync
    mfc0    $3,$9
    sw      $2,ES_DRAIN_CLOCK($5)
    sw      $3,ES_DRAIN_CLOCK+4($5)
2:
    lw      $2,12($7)
    andi    $2,$2,0x740
    bnez    $2,3f
     nop
    lw      $2,8($7)
    beq     $2,$13,4f
     nop
3:
    mfc0    $2,$9
    subu    $2,$2,$8
    sltiu   $2,$2,RHG_DEADLINE
    bnez    $2,2b
     nop
accu_empty_drain_abort:
    b       .
     ori    $27,$zero,2
4:
accu_empty_drain_return:
    b       .
     nop
    .balign 32
accu_empty_drain_end:
    .set pop

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.19.rdram_dpc_launch,"a",@progbits
    .balign 32
    .globl accu_lx_cpu, accu_lx_cpu_end, accu_lx_access, accu_lx_enter_owner
    .globl accu_lx_gate, accu_lx_enter_poll
accu_lx_cpu:
    lw      $10,LX_PLAN_ADDR($4)
    lw      $12,LX_PLAN_WAIT($4)
    addu    $12,$12,$8
    sw      $8,LX_CLOCK_ENTRY($5)
    mfc0    $2,$9
accu_lx_access:
    lw      $22,0($10)
    xori    $22,$22,LX_CONSUME
    mfc0    $3,$9
    sw      $2,LX_CLOCK_READ_LO($5)
    sw      $3,LX_CLOCK_READ_HI($5)
    sw      $22,LX_CLOCK_READ_VALUE($5)
1:
    mfc0    $2,$9
    subu    $2,$2,$12
    bltz    $2,1b
     nop
    move    $10,$zero
    move    $12,$zero
    mfc0    $8,$9
accu_lx_enter_owner:
    b       .
     nop

accu_lx_gate:
    /* The original gate hook's delay slot samples release close after SYNC. */
    sw      $2,LX_CLOCK_RELEASE_HI($5)
    addu    $19,$19,$8
2:
    mfc0    $2,$9
    subu    $2,$2,$19
    bltz    $2,2b
     nop
    mfc0    $25,$9
    sw      $4,0($7)
    sync
    mfc0    $22,$9
    mfc0    $11,$9
    sw      $17,4($7)
    sync
    mfc0    $1,$9
    sw      $25,LX_CLOCK_START_LO($5)
    sw      $22,LX_CLOCK_START_HI($5)
accu_lx_enter_poll:
    b       .
     nop
    .balign 32
accu_lx_cpu_end:
    .set pop

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.20.rdram_sp_release_window,"a",@progbits
    .balign 32
    .globl accu_er_cpu, accu_er_cpu_end, accu_er_write, accu_er_sled, accu_er_release, accu_er_return
accu_er_cpu:
    lw      $21,INC_PLAN_OWNER_END($4)
    lw      $13,ER_PLAN_ENTRY($4)
    lw      $16,ER_PLAN_WAIT($4)
    lw      $4,INC_PLAN_NEXT($4)
    lui     $15,0xa440
    addu    $16,$16,$8
1:
    mfc0    $2,$9
    subu    $2,$2,$16
    bltz    $2,1b
     nop
    mfc0    $30,$9
    jr      $13
accu_er_write:
     nop
    /* The selected entry executes SYNC, MFC0 Count, then exactly the
       programmed leading NOPs. All entries converge at one release PC. */
accu_er_sled:
    .rept ER_MAX_NOPS + 2
    nop
    .endr
    mfc0    $9,$9
accu_er_release:
    sw      $24,16($6)
    sync
    mfc0    $2,$9
accu_er_return:
    b       .
     addiu  $8,$9,-6                /* Keep DSE1's release-relative cut convention. */
    .balign 32
accu_er_cpu_end:
    .set pop

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.23.rdram_command_write_rsp,"a",@progbits
    .balign 8
    .globl accu_command_write_retire,accu_command_write_signal,accu_command_write_retire_end
accu_command_write_retire:
    /* Installed in the idle tail of the first-grant RSP image. */
    ori     $18,$zero,4096
1:  mfc0    $11,$6
    beqz    $11,2f
     addiu  $18,$18,-1
    bnez    $18,1b
     nop
2:  mfc0    $21,$4
accu_command_write_signal:
    mtc0    $12,$4                   /* Assert IP2 just after observing idle. */
    mfc0    $19,$9
    mfc0    $20,$10
    sw      $16,CWW_SP_TAP_STATUS($zero)
    sw      $17,CWW_DPC_TAP_STATUS($zero)
    sw      $19,CWW_RETIRE_END($zero)
    sw      $20,CWW_RETIRE_CURRENT($zero)
    sw      $21,CWW_RETIRE_STATUS($zero)
accu_command_write_retire_end:
    .set pop

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.14.rdram_dpc_count,"a",@progbits
    .balign 32
    .globl accu_dpc_count_worker, accu_dpc_count_worker_end
    .globl accu_dpc_count_seed, accu_dpc_count_start, accu_dpc_count_end, accu_dpc_count_access
/* All timed state lives in registers. The launch is a fresh VI edge seen
   through Cause.IP2 while CPU interrupt delivery is masked. */
accu_dpc_count_worker:
    addiu   $sp,$sp,-80
    sd      $16,0($sp)
    sd      $17,8($sp)
    sd      $18,16($sp)
    sd      $19,24($sp)
    sd      $20,32($sp)
    sd      $21,40($sp)
    sd      $22,48($sp)
    sd      $23,56($sp)
    sd      $30,64($sp)
1:
    cache   0x14,0($6)
    addiu   $6,$6,32
    bne     $6,$7,1b
     nop
    lw      $6,0($4)               /* Tap address. */
    lw      $7,4($4)               /* Replacement word or register sham operand. */
    lw      $8,8($4)
    lw      $9,12($4)
    lw      $10,16($4)
    lw      $14,20($4)
    lui     $4,0xa410
    move    $16,$zero
    lui     $11,0x0020             /* About 45 ms for a fresh field edge. */
    mfc0    $15,$9
2:
    mfc0    $12,$9
    mfc0    $13,$13
    andi    $13,$13,0x0400
    bnez    $13,3f
     nop
    subu    $13,$12,$15
    sltu    $13,$13,$11
    bnez    $13,2b
     move   $16,$12
    b       .Ldpc_count_return
     sw     $zero,0($5)
3:
    mfc0    $17,$9
    lui     $13,0xa440
    lw      $11,16($13)
    sw      $zero,0($13)           /* Stop the already empty-window VI. */
    sync
    mfc0    $18,$9
accu_dpc_count_seed:
    mtc0    $14,$9
    nop
    nop
    nop
    mfc0    $19,$9
    mfc0    $20,$9
accu_dpc_count_start:
    sw      $8,0($4)
    sync
    mfc0    $21,$9
    mfc0    $22,$9
accu_dpc_count_end:
    sw      $9,4($4)
    jr      $10
     mfc0   $23,$9
    .rept DPC_COUNT_SLIDE_MAX
    nop
    .endr
    .globl accu_dpc_count_open
accu_dpc_count_open:
    mfc0    $24,$9
accu_dpc_count_access:
    sw      $7,0($6)               /* Patched to one LW or NOP in other visits. */
    or      $7,$7,$zero
    mfc0    $25,$9
    sync
    mfc0    $30,$9
    sw      $16,0($5)
    sw      $17,4($5)
    sw      $18,8($5)
    sw      $19,12($5)
    sw      $20,16($5)
    sw      $21,20($5)
    sw      $22,24($5)
    sw      $23,28($5)
    sw      $24,32($5)
    sw      $25,36($5)
    sw      $30,40($5)
    sw      $7,44($5)
    sw      $11,48($5)
    ori     $2,$zero,1
    sw      $2,52($5)
.Ldpc_count_return:
    ld      $16,0($sp)
    ld      $17,8($sp)
    ld      $18,16($sp)
    ld      $19,24($sp)
    ld      $20,32($sp)
    ld      $21,40($sp)
    ld      $22,48($sp)
    ld      $23,56($sp)
    ld      $30,64($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32
accu_dpc_count_worker_end:
    .set pop

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.32.sp_irq_publication,"a",@progbits
    .balign 32
    .globl accu_sip_cpu, accu_sip_cpu_end, accu_sip_release, accu_sip_access
accu_sip_cpu:
    /* a0 = trace, a1 = read address, a2 = delay in CPU clocks,
       a3 = installed entry. Prefill the whole path before releasing SP. */
    addiu   $t0,$a3,accu_sip_cpu_end-accu_sip_cpu
    move    $t1,$a3
1:  cache   0x14,0($t1)
    addiu   $t1,$t1,32
    bne     $t1,$t0,1b
     nop
    addiu   $t9,$a3,.Lsip_sample-accu_sip_cpu
    sll     $t1,$a2,2
    subu    $t9,$t9,$t1
    lui     $t4,0xa404
    ori     $t5,$zero,1
    .balign 32
    mfc0    $t0,$9
accu_sip_release:
    sw      $t5,16($t4)
    sync
    mfc0    $t1,$9
    jr      $t9
     nop
    .rept 728
    nop
    .endr
.Lsip_sample:
    mfc0    $t2,$9
accu_sip_access:
    lw      $t3,0($a1)
    or      $t3,$t3,$zero
    mfc0    $t4,$9
    sw      $t0,0($a0)
    sw      $t1,4($a0)
    sw      $t2,8($a0)
    sw      $t4,12($a0)
    jr      $ra
     sw     $t3,16($a0)
    .balign 32
accu_sip_cpu_end:

    .balign 16
    .globl accu_sip_rsp, accu_sip_rsp_end, accu_sip_marker, accu_sip_stop
accu_sip_rsp:
    lui     $8,0x49a7
    .rept 240
    addiu   $8,$8,1
    .endr
accu_sip_marker:
    sw      $8,0x100($zero)
    ori     $8,$zero,0x400       /* SET_SIG0 */
    mtc0    $8,$4
    lw      $8,0xfc($zero)       /* Prepared final SP_STATUS command. */
accu_sip_stop:
    mtc0    $8,$4
    sw      $8,0x104($zero)      /* Independent successor retirement witness. */
    sw      $8,0x108($zero)      /* The next slot must leave the guard unchanged. */
    break
    nop
accu_sip_rsp_end:
    .set pop

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.34.sp_cause_phase,"a",@progbits
    .balign 32
    .globl accu_scp_cpu, accu_scp_cpu_end, accu_scp_release
    .globl accu_scp_access, accu_scp_adjacent, accu_scp_spaced
accu_scp_cpu:
    /* a0 = record, a1 = MMIO address, a2 = phase:tap clocks, a3 = entry. */
    addiu   $t0,$a3,accu_scp_cpu_end-accu_scp_cpu
    move    $t1,$a3
1:  cache   0x14,0($t1)
    addiu   $t1,$t1,32
    bne     $t1,$t0,1b
     nop
    srl     $t1,$a2,16
    andi    $t9,$a2,0xffff
    subu    $t9,$t9,$t1
    sll     $t1,$t1,2
    sll     $t9,$t9,2
    addiu   $t8,$a3,.Lscp_pre_end-accu_scp_cpu
    subu    $t8,$t8,$t1
    addiu   $t0,$a3,.Lscp_sample-accu_scp_cpu
    subu    $t9,$t0,$t9
    lui     $t4,0xa404
    li      $t5,1
    move    $t3,$zero
    /* Align to a free-running Count edge. The realized anchor is retained. */
    mfc0    $t6,$9
    ori     $t0,$t6,63
    addiu   $t0,$t0,1
2:  mfc0    $t6,$9
    nop
    subu    $t1,$t6,$t0
    bltz    $t1,2b
     nop
    jr      $t8
     nop
    .rept 6
    nop
    .endr
.Lscp_pre_end:
    mfc0    $t0,$9
accu_scp_release:
    sw      $t5,16($t4)
    sync
    mfc0    $t1,$9
    jr      $t9
     nop
    .rept 440
    nop
    .endr
    /* Align access and both interchangeable consumers in one I-cache line. */
    .balign 32
.Lscp_sample:
    mfc0    $t2,$9
accu_scp_access:
    lw      $t3,0($a1)
accu_scp_adjacent:
    andi    $t7,$t3,0x400
accu_scp_spaced:
    nop
    mfc0    $t4,$9
    sw      $t6,0($a0)
    sw      $t0,4($a0)
    sw      $t1,8($a0)
    sw      $t2,12($a0)
    sw      $t4,16($a0)
    sw      $t3,20($a0)
    jr      $ra
     sw      $t7,24($a0)
    .balign 32
accu_scp_cpu_end:
    .set pop

#include "rsp_cpu_yield_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.62.rsp_cpu_yield,"a",@progbits
    .balign 32
    .globl accu_ytk_cpu, accu_ytk_offer, accu_ytk_release, accu_ytk_write, accu_ytk_tap
accu_ytk_cpu:
    /* a0 = trace, a1 = plan, a2 = installed image. Keep all stamps in
       registers until the separate one-shot or polling observer closes. */
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    addiu   $t0,$a2,YTK_IMAGE_BYTES
1:  cache   0x14,0($a2)
    addiu   $a2,$a2,32
    bne     $a2,$t0,1b
     nop
    sync
    addiu   $a3,$a2,.Lytk_release_pad-accu_ytk_cpu-YTK_IMAGE_BYTES
    lw      $t0,0($a1)              /* Peer target and END or sham value. */
    lw      $t1,4($a1)
    lw      $t4,8($a1)              /* Wait in Count after release. */
    lw      $t5,12($a1)             /* One observer address and polling mask. */
    lw      $t7,16($a1)
    lui     $t8,0xa404
    ori     $t9,$zero,1
    ori     $v1,$zero,0x400
    mfc0    $s0,$9
    ori     $t2,$zero,96
    divu    $zero,$s0,$t2
    mfhi    $t2
    subu    $s0,$s0,$t2
    addiu   $s0,$s0,192            /* Free-running Count grid, divisible by 3. */
    addiu   $t2,$s0,-48
2:  mfc0    $s2,$9
    nop
    subu    $t3,$s2,$t2
    bltz    $t3,2b
     nop
accu_ytk_offer:
    sw      $t1,0($t0)
    sync
    mfc0    $s3,$9
3:  mfc0    $s1,$9
    mfc0    $t6,$9
    subu    $t3,$s1,$s0
    bltz    $t3,3b
     nop
    /* Cancel the poll loop's age and half-Count at the release PC.
       A deliberately bounded sled also keeps a bad emulated anchor safe. */
    subu    $t0,$t6,$s1
    andi    $t0,$t0,1
    sll     $t3,$t3,1
    addu    $t3,$t3,$t0
    andi    $t3,$t3,15
    sll     $t3,$t3,2
    addu    $t3,$a3,$t3
    jr      $t3
     nop
.Lytk_release_pad:
    .rept 16
    nop
    .endr
    mfc0    $s4,$9
accu_ytk_release:
    sw      $t9,16($t8)
    sync
    mfc0    $s5,$9
    nop
    addu    $a1,$s5,$t4
    addiu   $t2,$a1,-YTK_PROBE_LEAD
.Lytk_before_write:
    mfc0    $t0,$9
    nop
    subu    $t3,$t0,$t2
    bltz    $t3,.Lytk_before_write
     nop
    mfc0    $a2,$9
    .globl accu_ytk_pre_tap
accu_ytk_pre_tap:
    lw      $t4,0($t5)             /* DMEM result or a register-only slot. */
    or      $t4,$t4,$zero
    mfc0    $a3,$9
    move    $t2,$a1
4:  mfc0    $t0,$9
    nop
    subu    $t3,$t0,$t2
    bltz    $t3,4b
     nop
    mfc0    $s6,$9
accu_ytk_write:
    sw      $v1,16($t8)            /* Patched to NOP in the no-write arm. */
    sync
    mfc0    $s7,$9
    move    $v0,$zero
5:  mfc0    $t0,$9
accu_ytk_tap:
    lw      $t3,0($t5)             /* Or mfc0 $t3,Cause, at the same PC. */
    or      $t3,$t3,$zero
    mfc0    $t1,$9
    beqz    $t7,6f
     and    $t2,$t3,$t7
    bnez    $t2,6f
     nop
    subu    $t2,$t1,$s5
    sltiu   $t2,$t2,YTK_LIMIT
    bnez    $t2,5b
     move   $v0,$t0
6:  sw      $s0,0($a0)
    sw      $s1,4($a0)
    sw      $s2,8($a0)
    sw      $s3,12($a0)
    sw      $s4,16($a0)
    sw      $s5,20($a0)
    sw      $s6,24($a0)
    sw      $s7,28($a0)
    sw      $t0,32($a0)
    sw      $t1,36($a0)
    sw      $t3,40($a0)
    sw      $v0,44($a0)
    sw      $t6,48($a0)
    sw      $a2,52($a0)
    sw      $a3,56($a0)
    sw      $t4,60($a0)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .org accu_ytk_cpu + YTK_IMAGE_BYTES

    .balign 16
    .globl accu_ytk_rsp, accu_ytk_rsp_poll, accu_ytk_rsp_break, accu_ytk_rsp_end
accu_ytk_rsp:
    ori     $8,$zero,YTK_ITERATIONS
    move    $9,$zero
7:
    .rept YTK_ADDITIONS
    addiu   $9,$9,1
    .endr
accu_ytk_rsp_poll:
    mfc0    $10,$4
    andi    $10,$10,0x80           /* SIG0, the CPU's request. */
    bnez    $10,8f
     addiu  $8,$8,-1
    bnez    $8,7b
     nop
    lui     $11,(YTK_NORMAL >> 16)
    b       9f
     ori    $11,$11,(YTK_NORMAL & 0xffff)
8:  lui     $11,(YTK_YIELDED >> 16)
    ori     $11,$11,(YTK_YIELDED & 0xffff)
9:  sw      $9,YTK_WORK($zero)
    sw      $11,YTK_RESULT($zero)
accu_ytk_rsp_break:
    break
    sw      $11,YTK_GUARD($zero)
accu_ytk_rsp_end:
    .set pop
