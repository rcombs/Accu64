    .balign 32
    .globl accu_row_cpu, accu_row_cpu_end, accu_row_cpu_load
    .globl accu_row_inc_dispatch, accu_row_inc_save_site
    .globl accu_row_inc_worker, accu_row_inc_save, accu_row_inc_end
    .globl accu_row_inc_poll_hook, accu_row_inc_poll
    .globl accu_row_inc_old_end, accu_row_inc_gate
    .globl accu_row_inc_owner_length, accu_row_inc_owner_offer
    .globl accu_row_inc_release
    .globl accu_row_cpu_after_demand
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
accu_row_cpu_after_demand:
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
accu_row_inc_owner_length:
    ori     $2,$zero,PGO_OWNER_LONG_BYTES-1
    mfc0    $30,$9
    beqz    $16,1f
     nop
accu_row_inc_owner_offer:
    sw      $2,8($6)
accu_row_inc_old_end:
1:
    sw      $21,4($7)                /* Empty END for an SP incumbent or sham. */
    sync
    mfc0    $21,$9
accu_row_inc_release:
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
