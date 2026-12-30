#include "reset_timing_layout.h"
#include "../si/si_serial_phase.inc"

    .set push
    .set noat
    .set noreorder
    .section .rodata.reset_timing,"a",@progbits
    .balign 32
    .globl rit_wait, rit_wait_end, rit_watch_vector, rit_watch_load, rit_watch_epc
    .globl rit_wait_sample, rit_wait_update, rit_wait_store, rit_wait_update_end
    .globl rit_watch_load_end, rit_watch_handler, rit_watch_handler_end
    .globl rit_prenmi_callback
    .globl rit_reset_vector, rit_reset_vector_end
    .globl rit_reset_runner, rit_reset_runner_end
    .globl rit_entry_vector, rit_entry_vector_end, rit_entry_runner, rit_entry_runner_end
    .globl rit_progress_runner, rit_progress_runner_end
    .globl rit_si_runner, rit_si_runner_end
    .globl rit_reply_runner, rit_reply_runner_end
    .globl rit_reply_vector, rit_reply_vector_end
    .globl rit_reply_dispatch, rit_reply_dispatch_end
    .globl rit_reply_hot, rit_reply_hot_end
    .globl rit_reply_relay, rit_reply_relay_end
    .globl rit_phase_vector, rit_phase_vector_end
    .globl rit_phase_hot, rit_phase_hot_end
    .globl rit_grid_vector, rit_grid_vector_end, rit_grid_late, rit_grid_late_end
    .globl rit_grid_call, rit_grid_timer_call
    .globl rit_timer_body, rit_timer_end, rit_timer_read
    .globl rit_timer_fill_limit, rit_timer_first_port
    .globl rit_timer_origin_fill, rit_timer_origin_entry
    .globl rit_timer_origin_count, rit_timer_origin_word, rit_timer_origin_far, rit_timer_origin_end
    .globl rit_timer_carry_high, rit_timer_carry_low, rit_timer_release_age, rit_timer_carry_release_age
    .globl rit_timer_divide, rit_timer_settled_entry, rit_timer_settled_fill, rit_timer_settled_end
    .globl rit_split_hot, rit_split_hot_end
    .globl rit_split_close, rit_bank_hot, rit_bank_hot_end, rit_bank_jump
    .globl rit_bank_train_hot, rit_bank_train_hot_end
    .globl rit_cadence_vector, rit_cadence_vector_end
    .globl rit_cadence_hot, rit_cadence_end, rit_cadence_body
    .globl rit_cadence_first, rit_cadence_second, rit_cadence_middle
    .globl rit_cadence_call, rit_cadence_long_call, rit_cadence_long_end
    .globl rit_cadence_long_body, rit_cadence_long_read
rit_wait:
    /* a0 is the Count budget, a1 selects SDK PRE-NMI delivery.
       The no-watch control masks interrupts and reads IP4 directly.
       Both visits keep devices quiet until reset or timeout. */
    lui     $t0,RIT_RETAIN>>16
    ori     $t0,$t0,RIT_RETAIN&0xffff
    mfc0    $t1,$9
    nop
    nop
    sw      $t1,RIT_BEGIN($t0)
    bnez    $a1,7f
     move   $a2,$t1
1:
    mfc0    $t2,$9
    mfc0    $t3,$13
    subu    $t4,$t2,$t1
    andi    $v1,$t3,RIT_IP4
    bnez    $v1,2f
     sltu   $t4,$t4,$a0
    beqz    $t4,5f
     move   $a2,$t2
    b       1b
     nop
2:
    mfc0    $t4,$9
    sw      $a2,RIT_NEGATIVE($t0)
    sw      $t3,RIT_CAUSE($t0)
    sw      $t4,RIT_POSITIVE($t0)
    ori     $t5,$zero,RIT_PRENMI
    sw      $t5,RIT_STATE($t0)
    addiu   $t5,$t0,RIT_SAMPLE_A
    addiu   $t6,$t4,-RIT_PERIOD

    /* Alternate aligned value/complement checkpoints. Even if NMI
       interrupts an update, the other slot can still be verified. */
rit_wait_sample:
3:
    mfc0    $t2,$9
    nop
    nop
    subu    $t4,$t2,$t1
    sltu    $t4,$t4,$a0
    beqz    $t4,5f
     subu   $t4,$t2,$t6
    sltiu   $t4,$t4,RIT_PERIOD
    bnez    $t4,3b
     nor    $t8,$t2,$zero
rit_wait_update:
    dsll32  $t7,$t2,0
    dsll32  $t8,$t8,0
    dsrl32  $t8,$t8,0
    or      $t7,$t7,$t8
rit_wait_store:
    sd      $t7,0($t5)
    xori    $t5,$t5,8
    b       3b
     move   $t6,$t2
rit_wait_update_end:
5:
    jr      $ra
     move   $v0,$zero
7:
    mfc0    $t2,$9
    lw      $t3,RIT_STATE($t0)
    subu    $t4,$t2,$t1
    sltu    $t4,$t4,$a0
    beqz    $t4,5b
     xori   $t3,$t3,RIT_PRENMI_SDK
    bnez    $t3,7b
     nop
    lw      $t4,RIT_POSITIVE($t0)
    addiu   $t5,$t0,RIT_SAMPLE_A
    b       3b
     addiu  $t6,$t4,-RIT_PERIOD
rit_wait_end:

    .balign 16
rit_prenmi_callback:
    mfc0    $t0,$9      /* SDK callback entry, after its interrupt prologue. */
    lui     $t1,RIT_RETAIN>>16
    ori     $t1,$t1,RIT_RETAIN&0xffff
    sw      $t0,RIT_POSITIVE($t1)
    mfc0    $t0,$14
    mfc0    $t2,$13
    ori     $t3,$zero,RIT_PRENMI_SDK
    sw      $t0,RIT_NEGATIVE($t1) /* EPC rather than a polling boundary. */
    sw      $t2,RIT_CAUSE($t1)
    jr      $ra
     sw     $t3,RIT_STATE($t1)

    .balign 16
rit_watch_vector:
    mfc0    $k1,$9      /* First instruction at the regular application vector. */
    j       RIT_WATCH_HANDLER
     nop
    nop

    .balign 16
rit_watch_load:
    lui     $t0,0xa404
rit_watch_epc:
    lw      $v0,0x10($t0)
    jr      $ra
     nop
rit_watch_load_end:

    .balign 16
rit_watch_handler:
    lui     $k0,RIT_WATCH_SAMPLE>>16
    sw      $k1,(RIT_WATCH_SAMPLE&0xffff)($k0)
    mfc0    $k1,$13
    mtc0    $zero,$18   /* One shot. ERET reissues the application's harmless LW. */
    nop
    sw      $k1,((RIT_WATCH_SAMPLE&0xffff)+4)($k0)
    mfc0    $k1,$14
    nop
    nop
    sw      $k1,((RIT_WATCH_SAMPLE&0xffff)+8)($k0)
    mfc0    $k1,$12
    nop
    nop
    sw      $k1,((RIT_WATCH_SAMPLE&0xffff)+12)($k0)
    eret
     nop
rit_watch_handler_end:

    .macro rit_reset_stamp
    mfc0    $k1,$9
    lui     $k0,RIT_EARLY_RECORD>>16
    sw      $k1,(RIT_EARLY_RECORD&0xffff)($k0)
    .endm

    .macro rit_reset_metadata
    mfc0    $k1,$13
    mtc0    $zero,$18
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+4)($k0)
    mfc0    $k1,$14
    nop
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+8)($k0)
    mfc0    $k1,$12
    nop
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+12)($k0)
    mfc0    $k1,$16
    nop
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_EARLY_CONFIG)($k0)
    mfc0    $k1,$18
    nop
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_EARLY_DISARMED)($k0)
    .endm

    .macro rit_run_reset
    lui     $k1,RIT_RESET_RUNNER>>16
    ori     $k1,$k1,RIT_RESET_RUNNER&0xffff
    jr      $k1
     nop
    .endm

    .balign 16
rit_reset_vector:
    /* VR4300 §6.4.17. IPL1 restores the regular exception vector
       before polling SP_STATUS. Use only the kernel temporaries. */
    rit_reset_stamp
    rit_reset_metadata
    rit_run_reset
rit_reset_vector_end:

    .balign 16
rit_entry_vector:
    /* VR4300 §§6.3.3, 6.4.6 and 6.4.17. Keep the first vector
       instruction and the live application registers intact. */
    mfc0    $k1,$9
    lui     $k0,RIT_EARLY_RECORD>>16
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_ENTRY_TAP)($k0)
    j       RIT_RESET_RUNNER-0x20000000
     nop
rit_entry_vector_end:

    .balign 16
rit_entry_runner:
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_ENTRY_HITS)($k0)
    nop
    bnez    $k1,1f
     nop
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_ENTRY_TAP)($k0)
    sw      $t2,((RIT_EARLY_RECORD&0xffff)+RIT_ENTRY_LIVE)($k0)
    sw      $t6,((RIT_EARLY_RECORD&0xffff)+RIT_ENTRY_COMMITTED)($k0)
    sw      $k1,(RIT_EARLY_RECORD&0xffff)($k0)
    mfc0    $k1,$30
    nop
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_ENTRY_ERROR_EPC)($k0)
    rit_reset_metadata
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_ENTRY_NEXT_WATCH)($k0)
    nop
    mtc0    $k1,$18
    nop
    ori     $k1,$zero,1
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_ENTRY_HITS)($k0)
    lw      $k1,((RIT_RETAIN&0xffff)+RIT_NONCE)($k0)
    nop
    nor     $k1,$k1,$zero
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_EARLY_RECEIPT)($k0)
    sync
    mfc0    $k1,$9
    nop
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_ENTRY_LEAVE)($k0)
    sync
    eret
     nop
1:
    /* Clear Watch before reissuing the stock access, even on a wrong EPC. */
    mtc0    $zero,$18
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_ENTRY_TAP)($k0)
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_ENTRY_NEXT)($k0)
    mfc0    $k1,$13
    nop
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_ENTRY_NEXT+4)($k0)
    mfc0    $k1,$14
    nop
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_ENTRY_NEXT+8)($k0)
    mfc0    $k1,$12
    nop
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_ENTRY_NEXT+12)($k0)
    mfc0    $k1,$18
    nop
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_ENTRY_TAIL_WATCH)($k0)
    ori     $k1,$zero,2
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_ENTRY_HITS)($k0)
    sync
    mfc0    $k1,$9
    nop
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_ENTRY_NEXT_LEAVE)($k0)
    sync
    eret
     nop
rit_entry_runner_end:

    .balign 16
rit_reply_vector:
    rit_reset_stamp
    lui     $k0,RIT_REPLY_ROUTE>>16
    lw      $k1,(RIT_REPLY_ROUTE&0xffff)($k0)
    lui     $k0,RIT_EARLY_RECORD>>16
    jr      $k1
     nop
rit_reply_vector_end:

    .balign 16
rit_reply_dispatch:
    rit_reset_metadata
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_REPLY_HITS)($k0)
    nop
    xori    $k1,$k1,1
    bnez    $k1,1f
     lui    $k0,RIT_REPLY_HOT>>16
    /* The store visitor warms the same I-cache lines for every arm, even
       if no third exception is scheduled. IPL2 executes uncached until
       the final visitor. The regular vector itself was just executed. */
    ori     $k0,$k0,RIT_REPLY_HOT&0xffff
    .irp offset,0,32,64,96,128,160,192,224
    cache   0x14,\offset($k0)
    .endr
    lui     $k0,RIT_REPLY_ROUTE>>16
    lw      $k1,(RIT_REPLY_LAST_ROUTE&0xffff)($k0)
    nop
    sw      $k1,(RIT_REPLY_ROUTE&0xffff)($k0)
    sync
1:
    lui     $k0,RIT_EARLY_RECORD>>16
    rit_run_reset
rit_reply_dispatch_end:

    .balign 32
rit_reply_hot:
    /* The first-vector Count has already been saved. Keep the original
       EPC and the two earlier records. Disarm before ERET even for an
       unexpected Watch, and let the warm verdict validate the witness. */
    rit_reset_metadata
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_REPLY_FINAL_WATCHLO)($k0)
    mfc0    $k1,$9
    nop
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_REPLY_WAIT_OPEN)($k0)
    lui     $k0,RIT_REPLY_HOT_WAIT>>16
    lw      $k0,(RIT_REPLY_HOT_WAIT&0xffff)($k0)
    nop
    addu    $k0,$k0,$k1
2:
    mfc0    $k1,$9
    nop
    nop
    subu    $k1,$k1,$k0
    bltz    $k1,2b
     nop
    mfc0    $k1,$9
    lui     $k0,RIT_EARLY_RECORD>>16
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_REPLY_WAIT_CLOSE)($k0)
    /* The regular store handler left the generation receipt and the
       two precise hits. Record the third only after the stamp and disarm. */
    ori     $k1,$zero,3
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_REPLY_HITS)($k0)
    sync
    mfc0    $k1,$9
    nop
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_PROGRESS_LEAVE)($k0)
    sync
    eret
     nop
rit_reply_hot_end:

    .balign 16
rit_reply_relay:
    /* WatchLo matches an address, so arming a second write Watch in the
       first store handler would trap its own reissue. The stock SI_STATUS
       load here follows the untouched first PIF read. Its own precise
       Watch lets us rearm before the subsequent PIF store. */
    rit_reset_metadata
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+8)($k0)
    lui     $k0,RIT_REPLY_RELAY_EPC>>16
    ori     $k0,$k0,RIT_REPLY_RELAY_EPC&0xffff
    bne     $k0,$k1,2f
     lui    $k0,RIT_EARLY_RECORD>>16
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+4)($k0)
    lui     $k0,0x8000
    ori     $k0,$k0,0x7c
    and     $k1,$k1,$k0
    ori     $k0,$zero,0x5c
    bne     $k0,$k1,2f
     lui    $k0,RIT_EARLY_RECORD>>16
    .irp offset,0,4,8,12
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+\offset)($k0)
    nop
    sw      $k1,((RIT_REPLY_RELAY_HIT&0xffff)+\offset)($k0)
    .endr
    lui     $k0,RIT_REPLY_ROUTE>>16
    lui     $k1,RIT_REPLY_DISPATCH>>16
    ori     $k1,$k1,RIT_REPLY_DISPATCH&0xffff
    sw      $k1,(RIT_REPLY_ROUTE&0xffff)($k0)
    lw      $k1,(RIT_REPLY_CURSOR&0xffff)($k0)
    nop
    addiu   $k1,$k1,RIT_REPLY_STEP_BYTES
    sw      $k1,(RIT_REPLY_CURSOR&0xffff)($k0)
    lw      $k1,4-RIT_REPLY_STEP_BYTES($k1)
    nop
    mtc0    $k1,$18
    nop
    nop
    nop
    mfc0    $k1,$18
    lui     $k0,RIT_EARLY_RECORD>>16
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_REPLY_FINAL_WATCHLO)($k0)
    ori     $k1,$zero,3
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_REPLY_HITS)($k0)
    sync
    mfc0    $k1,$9
    nop
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_PROGRESS_LEAVE)($k0)
    sw      $k1,((RIT_REPLY_RELAY_HIT&0xffff)+16)($k0)
    sync
2:
    eret
     nop
rit_reply_relay_end:

    .balign 32
rit_phase_vector:
    mfc0    $k1,$9
    lui     $k0,RIT_PHASE_SLOT>>16
    lw      $k0,(RIT_PHASE_SLOT&0xffff)($k0)
    nop
    j       RIT_PHASE_HOT
     sw     $k1,0($k0)
rit_phase_vector_end:

rit_grid_vector:
    mfc0   $k1,$9
    lui    $k0,RIT_PHASE_SLOT>>16
    lw     $k0,(RIT_PHASE_SLOT&0xffff)($k0)
    nop
    sw     $k1,0($k0)
    mfc0   $k1,$18
    lui    $k0,RIT_GRID_EPOCH_WATCH>>16
    ori    $k0,$k0,RIT_GRID_EPOCH_WATCH&0xffff
    bne    $k0,$k1,1f
     lui   $k0,RIT_PHASE_SLOT>>16
    lw     $k0,(RIT_PHASE_SLOT&0xffff)($k0)
    j      RIT_GRID_LATE
     nop
1:  lw     $k0,(RIT_PHASE_SLOT&0xffff)($k0)
    j      RIT_PHASE_HOT
     nop
rit_grid_vector_end:

    .macro rit_phase_worker warm_record, close
    /* VR4300 UM §6.4.17. Capture the precise Watch before rearming.
       The stage changes WatchLo only. ERET reissues the original access. */
    mfc0    $k1,$13
    mtc0    $zero,$18
    nop
    sw      $k1,4($k0)
    mfc0    $k1,$14
    nop
    nop
    sw      $k1,8($k0)
    mfc0    $k1,$12
    nop
    nop
    sw      $k1,12($k0)
    lw      $k1,4($k0)
    lui     $k0,0x8000
    ori     $k0,$k0,0x7c
    and     $k1,$k1,$k0
    ori     $k0,$zero,0x5c
    bne     $k0,$k1,5f
     lui    $k0,RIT_PHASE_PLAN>>16
    lw      $k0,(RIT_PHASE_PLAN&0xffff)($k0)
    nop
    lw      $k1,0($k0)
    lui     $k0,RIT_PHASE_SLOT>>16
    lw      $k0,(RIT_PHASE_SLOT&0xffff)($k0)
    nop
    lw      $k0,8($k0)
    nop
    bne     $k0,$k1,5f
     lui    $k0,RIT_PHASE_SLOT>>16

    /* Fill all handler lines at the first Watch only. The same setup
       runs in the anchored and unanchored visitors, before their paths
       diverge. Stock IPL2 runs uncached between the exceptions. */
    lw      $k1,(RIT_PHASE_SLOT&0xffff)($k0)
    lui     $k0,\warm_record>>16
    ori     $k0,$k0,\warm_record&0xffff
    bne     $k0,$k1,2f
     lui    $k0,RIT_PHASE_HOT>>16
    ori     $k0,$k0,RIT_PHASE_HOT&0xffff
    addiu   $k1,$k0,RIT_PHASE_HOT_BYTES
1:
    cache   0x14,0($k0)   /* CACHE Fill I, VR4300 UM ch. 16. */
    addiu   $k0,$k0,32
    bne     $k0,$k1,1b
     nop

2:
    lui     $k0,RIT_PHASE_PLAN>>16
    lw      $k0,(RIT_PHASE_PLAN&0xffff)($k0)
    nop
    lw      $k1,4($k0)
    nop
    mtc0    $k1,$18
    nop
    nop
    nop
    mfc0    $k1,$18
    lui     $k0,RIT_EARLY_RECORD>>16
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_EARLY_DISARMED)($k0)
    lw      $k1,((RIT_RETAIN&0xffff)+RIT_NONCE)($k0)
    nop
    nor     $k1,$k1,$zero
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_EARLY_RECEIPT)($k0)
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_REPLY_HITS)($k0)
    nop
    addiu   $k1,$k1,1
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_REPLY_HITS)($k0)

    lui     $k0,RIT_PHASE_PLAN>>16
    lw      $k1,(RIT_PHASE_PLAN&0xffff)($k0)
    nop
    addiu   $k1,$k1,RIT_PHASE_STEP_BYTES
    sw      $k1,(RIT_PHASE_PLAN&0xffff)($k0)
    lw      $k1,8-RIT_PHASE_STEP_BYTES($k1)
    lw      $k0,(RIT_PHASE_SLOT&0xffff)($k0)
    beqz    $k1,4f
     nop
    lw      $k0,0($k0)
    nop
    addu    $k0,$k0,$k1
3:
    mfc0    $k1,$9
    nop
    nop
    subu    $k1,$k1,$k0
    bltz    $k1,3b
     nop
4:
    .ifnb \close
\close:
    .endif
    lui     $k0,RIT_PHASE_SLOT>>16
    lw      $k1,(RIT_PHASE_SLOT&0xffff)($k0)
    nop
    addiu   $k1,$k1,RIT_PHASE_HIT_BYTES
    sw      $k1,(RIT_PHASE_SLOT&0xffff)($k0)
    move    $k0,$k1
    sync
    /* Four instructions between this stamp and ERET, for every hit. */
    mfc0    $k1,$9
    nop
    nop
    sw      $k1,-4($k0)
    sync
5:
    eret
     nop
    .endm

    .balign 32
rit_phase_hot:
    rit_phase_worker RIT_PHASE_RECORD
rit_phase_hot_end:

    .balign 32
rit_split_hot:
    /* Slot zero is visited only by the prefix SP_STATUS Watch.
       Sample the uninterrupted poll registers before rearming.
       Both DPC paths enter the same worker with slot one selected. */
    li      $k1,RIT_PHASE_RECORD
    bne     $k1,$k0,1f
     lui    $k0,RIT_EARLY_RECORD>>16
    sw      $t2,((RIT_EARLY_RECORD&0xffff)+RIT_ENTRY_LIVE)($k0)
    sw      $t6,((RIT_EARLY_RECORD&0xffff)+RIT_ENTRY_COMMITTED)($k0)
    mfc0    $k1,$30
    nop
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_ENTRY_ERROR_EPC)($k0)
1:
    lui     $k0,RIT_PHASE_SLOT>>16
    lw      $k0,(RIT_PHASE_SLOT&0xffff)($k0)
    nop
    rit_phase_worker RIT_SPLIT_DPC_RECORD, rit_split_close
rit_split_hot_end:

rit_bank_jump:
    j       RIT_BANK_HOT
     nop

    .macro rit_bank_observer train
    /* Substitute only the two cursor loads before the common exit.
       Use the cadence workspace for full-width GPR saves. No HI/LO,
       stack, Watch, VI or RI write is needed. */
    lui     $k0,RIT_BANK_SAVE>>16
    .set rit_bank_reg, RIT_BANK_SAVE&0xffff
    .irp r,t0,t1,t2,t3,t4,t5,t6,t7,t8,t9,a0,a1,a2,a3,v0,v1
    sd      $\r,rit_bank_reg($k0)
    .set rit_bank_reg, rit_bank_reg+8
    .endr
    sd      $ra,(RIT_BANK_RA&0xffff)($k0)
    .if \train
    .set rit_bank_reg, RIT_BANK_TRAIN_SAVE&0xffff
    .irp r,s0,s1,s2,s3,s4
    sd      $\r,rit_bank_reg($k0)
    .set rit_bank_reg, rit_bank_reg+8
    .endr
    li      $s0,RIT_BANK_TRAIN_ADDRESS
    .endif
    lw      $t9,(RIT_PHASE_SLOT&0xffff)($k0)
    li      $t4,RIT_SPLIT_DPC_RECORD
    li      $t1,RIT_BANK_META
    li      $t0,RIT_BANK_TERMINAL
    beq     $t9,$t4,.Lbank_pick_launch\@
     nop
    .if \train
    addiu   $s0,$s0,RIT_BANK_TRAIN_STRIDE
    .endif
    b       .Lbank_picked\@
     addiu  $t1,$t1,8
.Lbank_pick_launch\@:
    li      $t0,RIT_BANK_LAUNCH
.Lbank_picked\@:
    lui     $t3,0xa440
    lw      $t4,0($t3)
    lw      $t5,0x1c($t3)
    lw      $t6,0x20($t3)
    lw      $t7,0x18($t3)
    sw      $t4,0($t0)
    sw      $t5,4($t0)
    sw      $t6,8($t0)
    sw      $t7,12($t0)
    li      $t3,0xa4700010
    lw      $t5,0($t3)
    lui     $a0,1                  /* RI_REFRESH.BANK */
    sw      $t5,0($t1)
    ori     $v1,$zero,1
.Lbank_start\@:
    .if \train
    addiu   $s1,$s0,RIT_BANK_TRAIN_HEADER
    move    $s3,$zero             /* Capture integrity flags. */
    .endif
    mfc0    $t2,$9
    li      $a3,RIT_BANK_LIMIT
    ori     $a1,$zero,RIT_BANK_EDGES
    addu    $a3,$a3,$t2
    move    $a2,$zero
    move    $ra,$zero
    mfc0    $t4,$9
    lw      $t5,0($t3)
    or      $t5,$t5,$zero
    .if \train
    mfc0    $s2,$9                 /* Last read's closing Count. */
    .endif
.Lbank_poll\@:
    mfc0    $t6,$9
    lw      $t7,0($t3)
    or      $t7,$t7,$zero           /* The after stamp follows the actual data. */
    mfc0    $t8,$9
    xor     $v0,$t7,$t5
    and     $v0,$v0,$a0
    bnez    $v0,.Lbank_edge\@
     nop
    subu    $v0,$t8,$t2
    sltiu   $v0,$v0,RIT_BANK_TIMEOUT
    beqz    $v0,.Lbank_timeout\@
     move   $t4,$t6
    .if \train
    move    $s2,$t8
    .endif
    b       .Lbank_poll\@
     move   $t5,$t7
.Lbank_edge\@:
    subu    $v0,$t8,$a3
    bgez    $v0,.Lbank_timeout\@
     ori    $v0,$zero,RIT_BANK_EDGES
    .if \train
    /* RI's high half includes BANK. Check that both reads differ from
       the RI snapshot only in BANK. VI fallback uses low bits. */
    lw      $s4,0($t1)
    xor     $s4,$s4,$t5
    xor     $t5,$t5,$t7
    or      $s4,$s4,$t5
    li      $k1,0xfffeffff
    and     $s4,$s4,$k1
    sltu    $s4,$zero,$s4
    sll     $s4,$s4,1
    or      $s3,$s3,$s4
    move    $s4,$zero             /* First transition has no step. */
    .endif
    bne     $a1,$v0,.Lbank_later\@
     nop
    sw      $t4,RIT_BANK_EDGE_FIRST($t0)
    sw      $t8,RIT_BANK_EDGE_FIRST+4($t0)
    b       .Lbank_next\@
     sw     $t7,RIT_BANK_EDGE_FIRST+8($t0)
.Lbank_later\@:
    subu    $v0,$t8,$t9
    sltu    $t5,$a2,$v0
    beqz    $t5,.Lbank_label\@
     nop
    move    $a2,$v0
.Lbank_label\@:
    /* The 525/3093 fixture uses the independently qualified SCL1
       cadence to label one- and two-line gaps. The raw endpoints,
       including the missed visible toggles, determine the rate. */
    addiu   $t5,$v0,-(RIT_BANK_NOMINAL-RIT_BANK_LINE_MARGIN)
    sltiu   $t5,$t5,2*RIT_BANK_LINE_MARGIN+1
    .if \train
    ori     $s4,$zero,1
    .endif
    bnez    $t5,.Lbank_next\@
     addiu  $ra,$ra,1
    addiu   $t5,$v0,-(2*RIT_BANK_NOMINAL-RIT_BANK_LINE_MARGIN)
    sltiu   $t5,$t5,2*RIT_BANK_LINE_MARGIN+1
    .if \train
    ori     $s4,$zero,2
    .endif
    bnez    $t5,.Lbank_next\@
     addiu  $ra,$ra,1
    /* Once invalid, the count remains negative for the whole train. */
    addiu   $ra,$zero,-512
    .if \train
    move    $s4,$zero
    .endif
.Lbank_next\@:
    .if \train
    /* Two big-endian words: close step, old open/close back from
       new close, new open back, line step, and observed RI high half. */
    ori     $v0,$zero,RIT_BANK_EDGES
    beq     $a1,$v0,.Lbank_pack\@
     move   $v0,$zero
    subu    $v0,$t8,$t9
.Lbank_pack\@:
    subu    $t5,$t8,$t4
    subu    $s2,$t8,$s2
    subu    $t9,$t8,$t6
    or      $k1,$t5,$s2
    or      $k1,$k1,$t9
    srl     $k1,$k1,8
    sltu    $k1,$zero,$k1
    or      $s3,$s3,$k1
    sll     $v0,$v0,16
    andi    $t5,$t5,255
    sll     $t5,$t5,8
    or      $v0,$v0,$t5
    andi    $s2,$s2,255
    or      $v0,$v0,$s2
    sw      $v0,0($s1)
    sll     $t9,$t9,24
    sll     $s4,$s4,16
    or      $t9,$t9,$s4
    ori     $v0,$zero,1
    beq     $v1,$v0,.Lbank_ri_value\@
     srl    $v0,$t7,16
    andi    $v0,$t7,0xffff
.Lbank_ri_value\@:
    or      $t9,$t9,$v0
    sw      $t9,4($s1)
    addiu   $s1,$s1,8
    move    $s2,$t8
    .endif
    addiu   $a1,$a1,-1
    move    $t9,$t8
    move    $t2,$t8
    beqz    $a1,.Lbank_last\@
     move   $t5,$t7
    b       .Lbank_poll\@
     move   $t4,$t6
.Lbank_last\@:
    sw      $t4,RIT_BANK_EDGE_LAST($t0)
    sw      $t8,RIT_BANK_EDGE_LAST+4($t0)
    b       .Lbank_publish\@
     sw     $t7,RIT_BANK_EDGE_LAST+8($t0)
.Lbank_timeout\@:
    xori    $v0,$v1,1
    bnez    $v0,.Lbank_unavailable\@
     nop
    /* Preserve the RI readback and try VI CURRENT without writes.
       Ignore its field bit when detecting a half-line counter step. */
    li      $t3,0xa4400010
    ori     $a0,$zero,0x3fe
    b       .Lbank_start\@
     ori    $v1,$zero,2
.Lbank_unavailable\@:
    move    $v1,$zero
    move    $t9,$t8
    move    $ra,$zero
.Lbank_publish\@:
    .if \train
    lui     $k1,RIT_RETAIN>>16
    lw      $v0,((RIT_RETAIN&0xffff)+RIT_NONCE)($k1)
    ori     $s4,$zero,RIT_BANK_EDGES
    subu    $s4,$s4,$a1
    sw      $s4,4($s0)
    sw      $s3,8($s0)
    sw      $v0,0($s0)
    .set rit_bank_reg, RIT_BANK_TRAIN_SAVE&0xffff
    .irp r,s0,s1,s2,s3,s4
    ld      $\r,rit_bank_reg($k0)
    .set rit_bank_reg, rit_bank_reg+8
    .endr
    .endif
    bgez    $ra,.Lbank_save_ordinals\@
     andi   $v0,$t1,8
    move    $ra,$zero
.Lbank_save_ordinals\@:
    srl     $v0,$v0,2
    lui     $t7,RIT_BANK_ORDINALS>>16
    addu    $v0,$v0,$t7
    sh      $ra,(RIT_BANK_ORDINALS&0xffff)($v0)
    lui     $t3,0xa440
    lw      $t7,0x10($t3)
    sll     $a2,$a2,16
    andi    $t7,$t7,0x3ff
    sll     $t7,$t7,2
    or      $t7,$t7,$a2
    or      $t7,$t7,$v1
    sw      $t7,4($t1)
    lw      $t4,(RIT_PHASE_SLOT&0xffff)($k0)
    li      $t2,RIT_SPLIT_DPC_RECORD
    bne     $t4,$t2,.Lbank_drain\@
     nop
    lw      $t2,(RIT_BANK_AGE&0xffff)($k0)
    b       .Lbank_wait\@
     addu   $t2,$t2,$t9
.Lbank_drain\@:
    lw      $t4,0($t4)
    li      $t2,RIT_BANK_DRAIN
    addu    $t2,$t2,$t4
.Lbank_wait\@:
    mfc0    $t8,$9
    nop
    nop
    subu    $t8,$t8,$t2
    bltz    $t8,.Lbank_wait\@
     nop
    lw      $t9,(RIT_BANK_RESUME&0xffff)($k0)
    .set rit_bank_reg, RIT_BANK_SAVE&0xffff
    .irp r,t0,t1,t2,t3,t4,t5,t6,t7,t8,t9,a0,a1,a2,a3,v0,v1
    .ifnc \r,t9
    ld      $\r,rit_bank_reg($k0)
    .endif
    .set rit_bank_reg, rit_bank_reg+8
    .endr
    ld      $ra,(RIT_BANK_RA&0xffff)($k0)
    lw      $k1,(RIT_PHASE_SLOT&0xffff)($k0)
    jr      $t9
     ld     $t9,((RIT_BANK_SAVE&0xffff)+72)($k0)
    .endm

    .balign 32
rit_bank_hot:
    rit_bank_observer 0
rit_bank_hot_end:

    .balign 32
rit_bank_train_hot:
    rit_bank_observer 1
rit_bank_train_hot_end:

    .balign 32
rit_cadence_vector:
    rit_reset_stamp
    j       RIT_CADENCE_HOT
     nop
rit_cadence_vector_end:

    .macro rit_cadence_read label,first,middle,last
    /* The sham annuls the same LW at every site. Discard its result
       after the dependency, without publishing any PIF data. */
    bnezl   $k1,1f
\label:
     lw     $at,0($k0)
1:  or      $at,$at,$zero
    si_count_taps \first,\middle,\last
    .endm

    .balign 32
rit_cadence_hot:
    rit_reset_metadata
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+4)($k0)
    lui     $k0,0x8000
    ori     $k0,$k0,0x7c
    and     $k1,$k1,$k0
    xori    $k1,$k1,0x5c
    bnez    $k1,.Lcadence_eret
     lui    $k0,RIT_EARLY_RECORD>>16
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+8)($k0)
    li      $k0,RIT_PROGRESS_TAIL_EPC
    beq     $k0,$k1,.Lcadence_tail
     addiu  $k0,$k0,(RIT_CADENCE_STOCK_EPC-RIT_PROGRESS_TAIL_EPC)
    bne     $k0,$k1,.Lcadence_eret
     lui    $k0,RIT_EARLY_RECORD>>16
    /* WatchLo is already disabled. Publish the nonce only at the
       stock first PIF LW, then reissue it with its original registers. */
    lw      $k1,((RIT_RETAIN&0xffff)+RIT_NONCE)($k0)
    nop
    nor     $k1,$k1,$zero
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_EARLY_RECEIPT)($k0)
    mfc0    $k1,$9
    nop
    nop
    b       .Lcadence_eret
     sw     $k1,((RIT_EARLY_RECORD&0xffff)+RIT_CADENCE_STOCK_LEAVE)($k0)

.Lcadence_tail:
    lui     $k0,RIT_EARLY_RECORD>>16
    .irp offset,0,4,8,12
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+\offset)($k0)
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_CADENCE_TAIL+\offset)($k0)
    .endr
    lui     $k0,RIT_CADENCE_SAVE>>16
    sd      $ra,(RIT_CADENCE_TAIL_RA&0xffff)($k0)
rit_cadence_call:
    bal     rit_cadence_body
     nop
    lui     $k0,RIT_CADENCE_SAVE>>16
    ld      $ra,(RIT_CADENCE_TAIL_RA&0xffff)($k0)
    li      $k1,RIT_CADENCE_STOCK_WATCH
    mtc0    $k1,$18
    nop
    nop
    nop
    mfc0    $k1,$18
    lui     $k0,RIT_EARLY_RECORD>>16
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_CADENCE_ARMED)($k0)
    mfc0    $k1,$9
    nop
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_CADENCE_TAIL_LEAVE)($k0)
    sync
.Lcadence_eret:
    eret
     nop

    .macro rit_cadence_regs op
    lui     $k0,RIT_CADENCE_SAVE>>16
    .set rit_cadence_offset, (RIT_CADENCE_SAVE&0xffff)
    .irp reg,at,v0,v1,a0,a1,a2,a3,t0,t1,t2,t3,t4,t5,t6,t7,t8,t9,s0,s1,s2,s3,s4,s5,s6,s7,gp,fp,ra
    \op     $\reg,rit_cadence_offset($k0)
    .set rit_cadence_offset, rit_cadence_offset+8
    .endr
    .endm

    .balign 32
rit_cadence_body:
    /* The Watch path has no stack. Save the original MIPS III GPRs
       outside the aperture and fill every copied sampler line first. */
    rit_cadence_regs sd
    li      $k0,RIT_CADENCE_HOT
    addiu   $t0,$k0,rit_cadence_end-rit_cadence_hot
1:  cache   0x14,0($k0)
    addiu   $k0,$k0,32
    bne     $k0,$t0,1b
     nop
    lui     $k0,RIT_CADENCE_SAVE>>16
    lw      $k1,(RIT_CADENCE_ACTIVE&0xffff)($k0)
    lw      $t9,(RIT_CADENCE_DWELL&0xffff)($k0)
    lui     $k0,RIT_EARLY_RECORD>>16
    mfc0    $at,$9
    nop
    nop
    sw      $at,((RIT_EARLY_RECORD&0xffff)+RIT_CADENCE_START)($k0)
    li      $k0,RIT_CADENCE_PORT
    rit_cadence_read rit_cadence_first,$s0,$s1,$s2
    rit_cadence_read rit_cadence_second,$s3,$s4,$s5
    rit_cadence_read .Lcadence_2,$s6,$s7,$a0
    rit_cadence_read .Lcadence_3,$a1,$a2,$a3
    beqz    $t9,.Lcadence_open
     addu   $v0,$a1,$t9
    subu    $v1,$a2,$a1
    bal     .Lcadence_gate
     addiu  $v1,$v1,-1
.Lcadence_open:
    si_count_taps $gp,$fp,$ra
    rit_cadence_read rit_cadence_middle,$t0,$t1,$t2
    rit_cadence_read .Lcadence_5,$t3,$t4,$t5
    rit_cadence_read .Lcadence_6,$t6,$t7,$t8
    rit_cadence_read .Lcadence_7,$t9,$v0,$v1

    lui     $k0,RIT_CADENCE_RECORD>>16
    .set rit_cadence_offset, (RIT_CADENCE_RECORD&0xffff)
    .irp reg,s0,s1,s2,s3,s4,s5,s6,s7,a0,a1,a2,a3,t0,t1,t2,t3,t4,t5,t6,t7,t8,t9,v0,v1,gp,fp,ra
    sw      $\reg,rit_cadence_offset($k0)
    .set rit_cadence_offset, rit_cadence_offset+4
    .endr
    /* Equalize the time spent in the tail handler across the load
       and annulled-control visits, after all the observed closes. */
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_CADENCE_START)($k0)
    nop
    addiu   $k1,$k1,RIT_CADENCE_MATCHED_AGE
1:  mfc0    $t0,$9
    nop
    nop
    subu    $t1,$t0,$k1
    bltz    $t1,1b
     nop
    sw      $t0,((RIT_CADENCE_RECORD&0xffff)+RIT_CADENCE_RELEASE)($k0)
    sync
    rit_cadence_regs ld
    jr      $ra
     nop
.Lcadence_gate:
    si_gate_count .Lcadence_open
    .balign 32
rit_cadence_end:

rit_cadence_long_body:
    rit_cadence_regs sd
    mfhi    $t0
    mflo    $t1
    sd      $t0,(RIT_CADENCE_LONG_HI&0xffff)($k0)
    sd      $t1,(RIT_CADENCE_LONG_LO&0xffff)($k0)
    li      $k0,RIT_CADENCE_HOT
    addiu   $t0,$k0,rit_cadence_long_end-rit_cadence_hot
1:  cache   0x14,0($k0)
    addiu   $k0,$k0,32
    bne     $k0,$t0,1b
     nop
    li      $v0,0x7fffffff     /* min close-to-close CPU clocks */
    move    $v1,$zero         /* max close-to-close CPU clocks */
    move    $gp,$zero         /* max close-to-next-offer Count */
    move    $fp,$v0           /* min close-to-next-offer Count */
    move    $ra,$zero         /* OR of grid and half errors */
    li      $a0,RIT_CADENCE_LONG_READS
    lui     $k0,RIT_CADENCE_SAVE>>16
    lw      $k1,(RIT_CADENCE_ACTIVE&0xffff)($k0)
    lui     $k0,RIT_EARLY_RECORD>>16
    mfc0    $t0,$9
    nop
    nop
    sw      $t0,((RIT_EARLY_RECORD&0xffff)+RIT_CADENCE_START)($k0)
    li      $k0,RIT_CADENCE_PORT

.Llong_offer:
    /* This loop uses one warmed LW PC and no trace stores.
       The opening tap is four CPU clocks before the LW. */
    mfc0    $t3,$9
    nop
    nop
    rit_cadence_read rit_cadence_long_read,$t0,$t1,$t2
    subu    $t6,$t1,$t0      /* Count half plus one */
    subu    $t5,$t2,$t0
    xori    $t5,$t5,3
    addiu   $t7,$t6,-1
    srl     $t7,$t7,1
    or      $ra,$ra,$t5
    or      $ra,$ra,$t7
    li      $t5,RIT_CADENCE_LONG_READS
    beq     $a0,$t5,.Llong_first
     subu   $t3,$t3,$a1
    subu    $t4,$t0,$a1
    sll     $t4,$t4,1
    addu    $t4,$t4,$t6
    subu    $t4,$t4,$a2
    /* Even on checkpoints the next offer stays inside the earlier
       qualified #4057 +360-Count aperture. Retain both extremes. */
    sltu    $t5,$t4,$v0
    beqz    $t5,1f
     nop
    move    $v0,$t4
1:  sltu    $t5,$v1,$t4
    beqz    $t5,2f
     nop
    move    $v1,$t4
2:  sltu    $t5,$t3,$fp
    beqz    $t5,3f
     nop
    move    $fp,$t3
3:  sltu    $t5,$gp,$t3
    beqz    $t5,4f
     nop
    move    $gp,$t3
4:  beqz    $k1,.Llong_checkpoint
     li     $t5,2*RIT_CADENCE_PERIOD
    divu    $zero,$t4,$t5
    mfhi    $t5
    or      $ra,$ra,$t5

.Llong_checkpoint:
    li      $t5,RIT_CADENCE_LONG_READS-RIT_CADENCE_LONG_BLOCK+1
    beq     $a0,$t5,.Llong_thirtytwo
     li     $t5,RIT_CADENCE_LONG_BLOCK+1
    beq     $a0,$t5,.Llong_sixtyfour
     li     $t5,1
    beq     $a0,$t5,.Llong_export
     nop
.Llong_next:
    move    $a1,$t0
    move    $a2,$t6
    b       .Llong_offer
     addiu  $a0,$a0,-1
.Llong_first:
    move    $s0,$t0
    move    $s1,$t1
    b       .Llong_next
     move   $s2,$t2
.Llong_thirtytwo:
    move    $s3,$t0
    move    $s4,$t1
    b       .Llong_next
     move   $s5,$t2
.Llong_sixtyfour:
    move    $s6,$t0
    move    $s7,$t1
    b       .Llong_next
     move   $a3,$t2

.Llong_export:
    lui     $k0,RIT_CADENCE_RECORD>>16
    li      $t5,RIT_CADENCE_LONG_READS+1
    subu    $t5,$t5,$a0
    .set rit_cadence_offset, (RIT_CADENCE_RECORD&0xffff)
    .irp reg,s0,s1,s2,s3,s4,s5,s6,s7,a3,t0,t1,t2,v0,v1,fp,gp,ra,t5
    sw      $\reg,rit_cadence_offset($k0)
    .set rit_cadence_offset, rit_cadence_offset+4
    .endr
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_CADENCE_START)($k0)
    li      $t1,RIT_CADENCE_LONG_AGE
    addu    $k1,$k1,$t1
1:  mfc0    $t0,$9
    nop
    nop
    subu    $t1,$t0,$k1
    bltz    $t1,1b
     nop
    sw      $t0,((RIT_CADENCE_RECORD&0xffff)+RIT_CADENCE_LONG_RELEASE)($k0)
    sync
    lui     $k0,RIT_CADENCE_SAVE>>16
    ld      $t0,(RIT_CADENCE_LONG_HI&0xffff)($k0)
    ld      $t1,(RIT_CADENCE_LONG_LO&0xffff)($k0)
    mthi    $t0
    mtlo    $t1
    rit_cadence_regs ld
    jr      $ra
     nop
    .balign 32
rit_cadence_long_end:
rit_cadence_long_call:
    /* Replace only the installed tail's BAL for these two profiles. */
    .word 0x04110000 | (((rit_cadence_long_body-rit_cadence_call-4)/4)&0xffff)

    .balign 32
rit_grid_late:
    /* The last in-flight Watch matches the standard Stage 1 ledger
       store. Disarm before consuming the record or touching SI. The
       ordinary 5-hit handler, including its exit sequence, is shared
       byte for byte with the older phase arms. */
    mtc0   $zero,$18
    nop
    lui    $k1,RIT_GRID_SAVE>>16
    sd     $t0,(RIT_GRID_SAVE&0xffff)+0($k1)
    sd     $t1,(RIT_GRID_SAVE&0xffff)+8($k1)
    sd     $t2,(RIT_GRID_SAVE&0xffff)+16($k1)
    sd     $t3,(RIT_GRID_SAVE&0xffff)+24($k1)
    sd     $ra,(RIT_GRID_SAVE&0xffff)+32($k1)
    lw     $t0,0($k0)
    lw     $t1,-4($k0)
    lui    $k0,RIT_GRID_IPL3_FIRST>>16
    lw     $t2,(RIT_GRID_IPL3_FIRST&0xffff)($k0)
    mfc0   $t3,$14
    subu   $t1,$t2,$t1
    subu   $t2,$t0,$t2
    lui    $k1,0x0010
    sltu   $t1,$t1,$k1
    sltu   $t2,$t2,$k1
    and    $t1,$t1,$t2
    lui    $k0,0xa400
    subu   $t2,$t3,$k0
    sltiu  $t2,$t2,0x1000
    and    $t1,$t1,$t2
    beqz   $t1,3f
     mfc0  $t2,$13
    lui    $k0,0x8000
    ori    $k0,$k0,0x7c
    and    $k0,$t2,$k0
    ori    $k1,$zero,0x5c
    bne    $k0,$k1,3f
     lui   $k0,RIT_GRID_ENTRY>>16
    sw     $t0,(RIT_GRID_ENTRY&0xffff)+0($k0)
    sw     $t2,(RIT_GRID_ENTRY&0xffff)+4($k0)
    sw     $t3,(RIT_GRID_ENTRY&0xffff)+8($k0)
    mfc0   $t0,$12
    lui    $t1,RIT_PHASE_RECORD>>16
    ori    $t1,$t1,RIT_PHASE_RECORD&0xffff
    sw     $t0,(RIT_GRID_ENTRY&0xffff)+12($k0)
    addiu  $t2,$k0,RIT_GRID_RETAIN&0xffff
    addiu  $t3,$t2,RIT_GRID_HITS_BYTES
1:  lw     $t0,0($t1)
    addiu  $t1,$t1,4
    sw     $t0,0($t2)
    addiu  $t2,$t2,4
    bne    $t2,$t3,1b
     nop
    lui    $k0,RIT_CADENCE_HOT>>16
    ori    $k0,$k0,RIT_CADENCE_HOT&0xffff
rit_grid_call:
    addiu  $k0,$k0,rit_cadence_body-rit_cadence_hot
    jalr   $k0
     nop
    lui    $k0,RIT_RETAIN>>16
    lw     $t0,(RIT_RETAIN&0xffff)+RIT_NONCE($k0)
    mfc0   $t1,$18
    lui    $k1,RIT_GRID_NONCE>>16
    sw     $t0,(RIT_GRID_NONCE&0xffff)($k1)
    sw     $t1,(RIT_EARLY_RECORD&0xffff)+RIT_EARLY_DISARMED($k0)
    mfc0   $t0,$9
    nop
    nop
    sw     $t0,(RIT_GRID_LEAVE&0xffff)($k1)
    sync
3:  lui    $k1,RIT_GRID_SAVE>>16
    ld     $t0,(RIT_GRID_SAVE&0xffff)+0($k1)
    ld     $t1,(RIT_GRID_SAVE&0xffff)+8($k1)
    ld     $t2,(RIT_GRID_SAVE&0xffff)+16($k1)
    ld     $t3,(RIT_GRID_SAVE&0xffff)+24($k1)
    ld     $ra,(RIT_GRID_SAVE&0xffff)+32($k1)
    eret
     nop
rit_grid_late_end:

rit_grid_timer_call:
    addiu   $k0,$k0,0

    /* Recover the original triplet from its first Count and two deltas.
       The high 16 bits are available for the first offer lead. */
    .macro rit_timer_tap reg
    dsll32  $\reg,$t0,0
    dsrl32  $\reg,$\reg,0
    dsll32  $t5,$t6,0
    or      $\reg,$\reg,$t5
    subu    $t5,$t2,$t0
    dsll32  $t5,$t5,8
    or      $\reg,$\reg,$t5
    .endm

    .balign 32
rit_timer_body:
    rit_cadence_regs sd
    mfhi    $t0
    mflo    $t1
    sd      $t0,(RIT_CADENCE_LONG_HI&0xffff)($k0)
    sd      $t1,(RIT_CADENCE_LONG_LO&0xffff)($k0)
    lw      $t0,(RIT_TIMER_SETTLED&0xffff)($k0)
    bnez    $t0,.Ltimer_admit
     mfc0   $t1,$14
    li      $t0,RIT_GRID_MODE_EPC
    bne     $t1,$t0,.Ltimer_restore
     nop
.Ltimer_admit:
    li      $k0,RIT_CADENCE_HOT
rit_timer_fill_limit:
    addiu   $t0,$k0,rit_timer_end-rit_timer_body
1:  cache   0x14,0($k0)
    addiu   $k0,$k0,32
    bne     $k0,$t0,1b
     nop
    li      $v0,0x7fffffff      /* minimum inter-close CPU clocks */
    move    $v1,$zero
    move    $fp,$v0           /* minimum next-offer Count from prior close */
    move    $gp,$zero
    move    $ra,$zero        /* accumulated timing integrity flags */
    move    $a3,$zero        /* three groups of 32 gap residues */
    move    $t8,$zero
    move    $t9,$zero
    li      $a0,RIT_CADENCE_LONG_READS
    lui     $k0,RIT_CADENCE_SAVE>>16
    lw      $k1,(RIT_CADENCE_ACTIVE&0xffff)($k0)
    lui     $k0,RIT_TIMER_RECORD>>16
    mfc0    $t0,$9
    nop
    nop
    sw      $t0,((RIT_TIMER_RECORD&0xffff)+RIT_TIMER_START)($k0)
rit_timer_first_port:
    li      $k0,RIT_CADENCE_PORT

.Ltimer_offer:
    mfc0    $t3,$9
    nop
    nop
    rit_cadence_read rit_timer_read,$t0,$t1,$t2
    subu    $t6,$t1,$t0
    subu    $t5,$t2,$t0
    xori    $t5,$t5,3
    addiu   $t7,$t6,-1
    srl     $t7,$t7,1
    or      $ra,$ra,$t5
    or      $ra,$ra,$t7
    li      $t5,RIT_CADENCE_LONG_READS
    beq     $a0,$t5,.Ltimer_first
     subu   $t4,$t0,$a1
    subu    $t3,$t3,$a1
    sll     $t4,$t4,1
    addu    $t4,$t4,$t6
    subu    $t4,$t4,$a2
    sltu    $t5,$t4,$v0
    beqz    $t5,1f
     nop
    move    $v0,$t4
1:  sltu    $t5,$v1,$t4
    beqz    $t5,2f
     nop
    move    $v1,$t4
2:  sltu    $t5,$t3,$fp
    beqz    $t5,3f
     nop
    move    $fp,$t3
3:  sltu    $t5,$gp,$t3
    beqz    $t5,4f
     nop
    move    $gp,$t3
4:  beqz    $k1,.Ltimer_checkpoint
     li     $t5,2*RIT_CADENCE_PERIOD

    /* Keep every gap's serial-word residue in registers. The host uses
       the exact extrema to unfold it when the range is under four words. */
rit_timer_divide:
    divu    $zero,$t4,$t5
    li      $t7,RIT_CADENCE_LONG_READS-1
    subu    $t7,$t7,$a0
    sll     $t5,$t7,1
    mfhi    $t3
    mflo    $t4
    andi    $t4,$t4,3
    dsllv   $t4,$t4,$t5
    or      $ra,$ra,$t3
.Ltimer_route_residue:
    sltiu   $t5,$t7,32
    bnez    $t5,.Ltimer_residue_first
     sltiu  $t5,$t7,64
    bnez    $t5,.Ltimer_residue_second
     nop
    b       .Ltimer_checkpoint
     or     $t9,$t9,$t4
.Ltimer_residue_first:
    b       .Ltimer_checkpoint
     or     $a3,$a3,$t4
.Ltimer_residue_second:
    or      $t8,$t8,$t4

.Ltimer_checkpoint:
    .irp index,7,15,31,47,63,79,95
    li      $t5,RIT_CADENCE_LONG_READS-\index
    beq     $a0,$t5,.Ltimer_tap_\index
     nop
    .endr
.Ltimer_next:
    move    $a1,$t0
    move    $a2,$t6
    b       .Ltimer_offer
     addiu  $a0,$a0,-1
.Ltimer_first:
    rit_timer_tap s0
    subu    $t3,$t0,$t3
    srl     $t5,$t3,16
    or      $ra,$ra,$t5
    dsll32  $t3,$t3,16
    b       .Ltimer_next
     or     $s0,$s0,$t3
    .macro rit_timer_checkpoint index,reg
.Ltimer_tap_\index:
    rit_timer_tap \reg
    b       .Ltimer_next
     nop
    .endm
    rit_timer_checkpoint 7,s1
    rit_timer_checkpoint 15,s2
    rit_timer_checkpoint 31,s3
    rit_timer_checkpoint 47,s4
    rit_timer_checkpoint 63,s5
    rit_timer_checkpoint 79,s6
.Ltimer_tap_95:
    rit_timer_tap s7
    lui     $k0,RIT_TIMER_RECORD>>16
    .set rit_cadence_offset, RIT_TIMER_RECORD&0xffff
    .irp reg,s0,s1,s2,s3,s4,s5,s6,s7,a3,t8,t9
    sd      $\reg,rit_cadence_offset($k0)
    .set rit_cadence_offset, rit_cadence_offset+8
    .endr
    lw      $k1,rit_cadence_offset($k0)
    .set rit_cadence_offset, rit_cadence_offset+4
    li      $t5,RIT_CADENCE_LONG_READS+1
    subu    $t5,$t5,$a0
    .irp reg,v0,v1,fp,gp,ra,t5
    sw      $\reg,rit_cadence_offset($k0)
    .set rit_cadence_offset, rit_cadence_offset+4
    .endr
rit_timer_release_age:
    lui     $t1,RIT_CADENCE_LONG_AGE>>16
    addu    $k1,$k1,$t1
1:  mfc0    $t0,$9
    nop
    nop
    subu    $t1,$t0,$k1
    bltz    $t1,1b
     nop
    sw      $t0,((RIT_TIMER_RECORD&0xffff)+RIT_TIMER_RELEASE)($k0)
    sync
.Ltimer_restore:
    lui     $k0,RIT_CADENCE_SAVE>>16
    ld      $t0,(RIT_CADENCE_LONG_HI&0xffff)($k0)
    ld      $t1,(RIT_CADENCE_LONG_LO&0xffff)($k0)
    mthi    $t0
    mtlo    $t1
    rit_cadence_regs ld
    jr      $ra
     nop
    .balign 32
rit_timer_end:
    /* Only the warm store-origin visitors enter here. The branch patch
       leaves the original port load's second instruction in its delay slot.
       One loop iteration is common to all visits. Each additional 32
       iterations moves the first offer by 96 CPU clocks. */
.Ltimer_origin_gate:
rit_timer_origin_count:
    ori     $t5,$zero,1
1:  addiu   $t5,$t5,-1
    bnez    $t5,1b
     nop
    lui     $k0,RIT_CADENCE_PORT>>16
    b       .Ltimer_offer
     ori    $k0,$k0,RIT_CADENCE_PORT&0xffff
    .balign 32
rit_timer_origin_end:
    /* Settled SITR can return a few CPU clocks off the otherwise
       continuous grid. Keep its nearest whole-word gap and validate the
       cumulative displacement at every close. The high half of RA
       carries the current CPU-clock displacement. The low half retains
       the failures and first nonzero gap displacement. */
.Ltimer_settled_gate:
    addiu   $t4,$t4,RIT_CADENCE_PERIOD
    divu    $zero,$t4,$t5
    subu    $t7,$t7,$a0
    mfhi    $t3
    mflo    $t4
    addiu   $t3,$t3,-RIT_CADENCE_PERIOD
    dsra32  $t5,$ra,0
    addu    $t5,$t5,$t3
    dsll32  $at,$ra,0
    dsrl32  $ra,$at,0
    dsll32  $at,$t5,0
    or      $ra,$ra,$at
    addiu   $t5,$t5,RIT_TIMER_SETTLED_SKEW
    sltiu   $at,$t5,2*RIT_TIMER_SETTLED_SKEW+1
    xori    $at,$at,1
    or      $ra,$ra,$at
    beqz    $t3,1f
     andi   $at,$ra,0xff00
    bnez    $at,1f
     addiu  $at,$t7,1
    sll     $at,$at,8
    or      $ra,$ra,$at
    addiu   $at,$t3,RIT_CADENCE_PERIOD
    sll     $at,$at,16
    or      $ra,$ra,$at
1:  sll     $t5,$t7,1
    andi    $t4,$t4,3
    b       .Ltimer_route_residue
     dsllv  $t4,$t4,$t5
    .balign 32
rit_timer_settled_end:
rit_timer_origin_fill:
    addiu   $t0,$k0,rit_timer_origin_end-rit_timer_body
rit_timer_settled_fill:
    addiu   $t0,$k0,rit_timer_settled_end-rit_timer_body
rit_timer_origin_entry:
    .word   0x10000000 | (((.Ltimer_origin_gate-rit_timer_first_port-4)/4)&0xffff)
rit_timer_settled_entry:
    .word   0x10000000 | (((.Ltimer_settled_gate-rit_timer_divide-4)/4)&0xffff)
rit_timer_origin_word:
    ori     $t5,$zero,RIT_TIMER_IDLE_LOOPS(1)
rit_timer_origin_far:
    ori     $t5,$zero,RIT_TIMER_IDLE_LOOPS(RIT_TIMER_ORIGIN_FAR_WORDS)
rit_timer_carry_high:
    /* The port branch delay slot holds the counter's high half. The
       long gate uses the same cached decrement, branch and LW PCs. */
    lui     $t5,RIT_TIMER_IDLE_LOOPS(RIT_TIMER_CARRY_WORDS)>>16
rit_timer_carry_low:
    .irp words,RIT_TIMER_CARRY_WORDS,(RIT_TIMER_CARRY_WORDS-RIT_TIMER_CARRY_STEP_WORDS),(RIT_TIMER_CARRY_WORDS+RIT_TIMER_CARRY_STEP_WORDS)
    ori     $t5,$t5,RIT_TIMER_IDLE_LOOPS(\words)&0xffff
    .endr
rit_timer_carry_release_age:
    lui     $t1,RIT_TIMER_CARRY_AGE>>16

    .balign 16
rit_reset_runner:
    /* The retained trap establishes where IPL2 got to. Only the
       expected DPC_STATUS read admits the call into the completed
       IMEM copy. IPL2 has already issued its normal ROM lock write. */
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+8)($k0)
    nop
    lui     $k0,RIT_DPC_WATCH_EPC>>16
    ori     $k0,$k0,RIT_DPC_WATCH_EPC&0xffff
    bne     $k0,$k1,9f
     lui    $k0,RIT_EARLY_RECORD>>16
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+4)($k0)
    nop
    andi    $k1,$k1,0x7c
    ori     $k0,$zero,0x5c
    bne     $k0,$k1,9f
     lui    $k0,RIT_EARLY_RECORD>>16
    lw      $k1,((RIT_RETAIN&0xffff)+16)($k0)
    ori     $k0,$zero,RIT_EMPTY_PROFILE
    beq     $k1,$k0,1f
     ori    $k0,$zero,RIT_MULT_PROFILE
    bne     $k1,$k0,9f
     lui    $k0,RIT_EARLY_RECORD>>16

1:
    /* The leaf's documented ABI has a0/a1 inputs, a2/a3 output
       pointers, and uses t6/t7 and HI/LO. Keep the interrupted
       state in separate scratch, outside the timed aperture. */
    lui     $k1,RIT_RESET_SAVE>>16
    ori     $k1,$k1,RIT_RESET_SAVE&0xffff
    sd      $ra,0($k1)
    sd      $a0,8($k1)
    sd      $a1,16($k1)
    sd      $a2,24($k1)
    sd      $a3,32($k1)
    sd      $t6,40($k1)
    sd      $t7,48($k1)
    mfhi    $t6
    mflo    $t7
    sd      $t6,56($k1)
    sd      $t7,64($k1)

    lui     $k0,RIT_EARLY_RECORD>>16
    lui     $a0,RIT_INPUT_A>>16
    ori     $a0,$a0,RIT_INPUT_A&0xffff
    lui     $a1,RIT_INPUT_B>>16
    ori     $a1,$a1,RIT_INPUT_B&0xffff
    ori     $a2,$k0,(RIT_EARLY_RECORD&0xffff)+RIT_CALL_PRODUCT_HIGH
    ori     $a3,$k0,(RIT_EARLY_RECORD&0xffff)+RIT_CALL_PRODUCT_LOW
    sw      $a0,((RIT_EARLY_RECORD&0xffff)+RIT_CALL_INPUT_A)($k0)
    sw      $a1,((RIT_EARLY_RECORD&0xffff)+RIT_CALL_INPUT_B)($k0)
    lw      $t6,((RIT_RETAIN&0xffff)+16)($k0)
    ori     $t7,$zero,RIT_EMPTY_PROFILE
    lui     $k1,RIT_MULT_TARGET>>16
    bne     $t6,$t7,2f
     ori    $t6,$k1,RIT_MULT_TARGET&0xffff
    ori     $t6,$k1,RIT_EMPTY_TARGET&0xffff
2:
    move    $k1,$t6
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_CALL_TARGET)($k0)
    sync

    /* Same caller, uncached IMEM and return instruction for both
       visits. Count brackets the call through the first return slot. */
    mfc0    $k0,$9
    jalr    $k1
     nop
    mfc0    $k1,$9
    lui     $t6,RIT_EARLY_RECORD>>16
    sw      $k0,((RIT_EARLY_RECORD&0xffff)+RIT_CALL_OPEN)($t6)
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_CALL_CLOSE)($t6)
    ori     $t7,$zero,RIT_CALL_RETURNED
    sw      $t7,((RIT_EARLY_RECORD&0xffff)+RIT_CALL_RETURN)($t6)

    lui     $k1,RIT_RESET_SAVE>>16
    ori     $k1,$k1,RIT_RESET_SAVE&0xffff
    ld      $t6,56($k1)
    ld      $t7,64($k1)
    mthi    $t6
    mtlo    $t7
    ld      $t6,40($k1)
    ld      $t7,48($k1)
    ld      $ra,0($k1)
    ld      $a0,8($k1)
    ld      $a1,16($k1)
    ld      $a2,24($k1)
    ld      $a3,32($k1)

9:
    lui     $k0,RIT_EARLY_RECORD>>16
    lw      $k1,((RIT_RETAIN&0xffff)+RIT_NONCE)($k0)
    nop
    nor     $k1,$k1,$zero
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_EARLY_RECEIPT)($k0)
    sync
    eret
     nop
rit_reset_runner_end:

    .balign 16
rit_progress_runner:
    /* All progress cuts share the same vector and this same tail.
       Keep EPC and the interrupted registers intact. On a delay-slot
       Watch, ERET reissues the branch with WatchLo already disarmed. */
    lw      $k1,((RIT_RETAIN&0xffff)+RIT_NONCE)($k0)
    nop
    nor     $k1,$k1,$zero
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_EARLY_RECEIPT)($k0)
    sync
    mfc0    $k1,$9
    nop
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_PROGRESS_LEAVE)($k0)
    sync
    eret
     nop
rit_progress_runner_end:

    .balign 16
rit_si_runner:
    /* Match the first tail handler in the sham and rearm visits.
       The next vector entry, if any, uses the same Count tap and
       clears WatchLo before returning. Only k0/k1 are scratch. */
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_SI_HITS)($k0)
    nop
    bnez    $k1,2f
     nop
    lw      $k1,(RIT_EARLY_RECORD&0xffff)($k0)
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_SI_TAIL_TRAP)($k0)
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+4)($k0)
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_SI_TAIL_TRAP+4)($k0)
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+8)($k0)
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_SI_TAIL_TRAP+8)($k0)
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+12)($k0)
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_SI_TAIL_TRAP+12)($k0)

    /* Rearm only on the expected tail read. The sham issues the
       same WatchLo write with both enable bits clear. */
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+8)($k0)
    lui     $k0,RIT_PROGRESS_TAIL_EPC>>16
    ori     $k0,$k0,RIT_PROGRESS_TAIL_EPC&0xffff
    bne     $k1,$k0,2f
     lui    $k0,RIT_EARLY_RECORD>>16
    lw      $k1,((RIT_RETAIN&0xffff)+16)($k0)
    nop
    xori    $k1,$k1,RIT_SI_ACTIVE_PROFILE
    sltiu   $k1,$k1,1
    subu    $k1,$zero,$k1
    lui     $k0,RIT_SI_STATUS_WATCH>>16
    ori     $k0,$k0,RIT_SI_STATUS_WATCH&0xffff
    and     $k1,$k1,$k0
    mtc0    $k1,$18
    lui     $k0,RIT_EARLY_RECORD>>16
    nop
    nop
    mfc0    $k1,$18
    nop
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_SI_ARMED_WATCHLO)($k0)

2:
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_SI_HITS)($k0)
    nop
    addiu   $k1,$k1,1
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_SI_HITS)($k0)
    lw      $k1,((RIT_RETAIN&0xffff)+RIT_NONCE)($k0)
    nop
    nor     $k1,$k1,$zero
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_EARLY_RECEIPT)($k0)
    sync
    mfc0    $k1,$9
    nop
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_PROGRESS_LEAVE)($k0)
    lw      $k0,((RIT_EARLY_RECORD&0xffff)+RIT_SI_HITS)($k0)
    nop
    xori    $k0,$k0,1
    bnez    $k0,3f
     lui    $k0,RIT_EARLY_RECORD>>16
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_SI_TAIL_LEAVE)($k0)
3:
    sync
    eret
     nop
rit_si_runner_end:

    /* Copy the vector's timing and exception metadata, with the
       closing timestamp filed by the common exit path below. */
    .macro rit_reply_save stage
    .irp slot,0,4,8,12
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+\slot)($k0)
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+\stage+\slot)($k0)
    .endr
    .endm

    .balign 16
rit_reply_runner:
    /* The vector has already disabled WatchLo. Validate the planned
       precise access before changing the next Watch or adding a wait. */
    lui     $k0,RIT_REPLY_CURSOR>>16
    lw      $k1,(RIT_REPLY_CURSOR&0xffff)($k0)
    nop
    lw      $k1,0($k1)
    lui     $k0,RIT_EARLY_RECORD>>16
    lw      $k0,((RIT_EARLY_RECORD&0xffff)+8)($k0)
    nop
    bne     $k1,$k0,7f
     lui    $k0,RIT_EARLY_RECORD>>16
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+4)($k0)
    lui     $k0,0x8000
    ori     $k0,$k0,0x7c
    and     $k1,$k1,$k0
    ori     $k0,$zero,0x5c
    bne     $k1,$k0,7f
     lui    $k0,RIT_EARLY_RECORD>>16

    lw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_REPLY_HITS)($k0)
    nop
    bnez    $k1,1f
     nop
    rit_reply_save RIT_REPLY_FIRST
    b       2f
     nop
1:
    xori    $k1,$k1,1
    bnez    $k1,2f
     nop
    rit_reply_save RIT_REPLY_SECOND

2:
    lui     $k0,RIT_REPLY_CURSOR>>16
    lw      $k1,(RIT_REPLY_CURSOR&0xffff)($k0)
    nop
    lw      $k1,8($k1)
    nop
    bltz    $k1,4f
     lui    $k0,RIT_EARLY_RECORD>>16

    /* Only the bounded Count loop varies between dwell arms. The
       fixed opening setup and final sample are included in its bracket. */
    mfc0    $k1,$9
    nop
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_REPLY_WAIT_OPEN)($k0)
    lui     $k0,RIT_REPLY_CURSOR>>16
    lw      $k0,(RIT_REPLY_CURSOR&0xffff)($k0)
    nop
    lw      $k0,8($k0)
    nop
    addu    $k0,$k0,$k1
3:
    mfc0    $k1,$9
    nop
    nop
    subu    $k1,$k1,$k0
    bltz    $k1,3b
     nop
    mfc0    $k1,$9
    lui     $k0,RIT_EARLY_RECORD>>16
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_REPLY_WAIT_CLOSE)($k0)

4:
    lui     $k0,RIT_REPLY_CURSOR>>16
    lw      $k1,(RIT_REPLY_CURSOR&0xffff)($k0)
    nop
    addiu   $k1,$k1,RIT_REPLY_STEP_BYTES
    sw      $k1,(RIT_REPLY_CURSOR&0xffff)($k0)
    lw      $k1,4-RIT_REPLY_STEP_BYTES($k1)
    nop
    mtc0    $k1,$18
    nop
    nop
    nop
    mfc0    $k1,$18
    lui     $k0,RIT_EARLY_RECORD>>16
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_REPLY_FINAL_WATCHLO)($k0)
    lw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_REPLY_HITS)($k0)
    nop
    addiu   $k1,$k1,1
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_REPLY_HITS)($k0)
    lw      $k1,((RIT_RETAIN&0xffff)+RIT_NONCE)($k0)
    nop
    nor     $k1,$k1,$zero
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_EARLY_RECEIPT)($k0)
    sync
    mfc0    $k1,$9
    nop
    nop
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_PROGRESS_LEAVE)($k0)
    lw      $k0,((RIT_EARLY_RECORD&0xffff)+RIT_REPLY_HITS)($k0)
    nop
    xori    $k0,$k0,1
    bnez    $k0,5f
     lui    $k0,RIT_EARLY_RECORD>>16
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_REPLY_FIRST+16)($k0)
    b       6f
     nop
5:
    lw      $k0,((RIT_EARLY_RECORD&0xffff)+RIT_REPLY_HITS)($k0)
    nop
    xori    $k0,$k0,2
    bnez    $k0,6f
     lui    $k0,RIT_EARLY_RECORD>>16
    sw      $k1,((RIT_EARLY_RECORD&0xffff)+RIT_REPLY_SECOND+16)($k0)
6:
    sync
7:
    eret
     nop
rit_reply_runner_end:
    .set pop
