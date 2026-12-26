#include "si_owner_restore_layout.h"
#include "rdram_fixtures.h"

    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.4.si_owner_restore,"a",@progbits
    .balign 32
    .globl si_owner_restore_lead,si_owner_restore_image,si_owner_restore_poll,si_owner_restore_end,si_owner_recent_adjacent
/* Follow the quiet PIF program with the PXR1 k=1 or k=166 acquisition.
   The final read excludes a two-word deferral and projects the offer
   inside the post-refresh aperture. */
si_owner_restore_lead:
.Lguard_train:
    li      $t0,ACCU_SCRATCH_BASE + ACCU_SI_STREAM_CODE_OFFSET - SOW_PREFIX
    addiu   $t1,$t0,SOW_PREFIX
.Lguard_warm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lguard_warm
     nop
    li      $s5,37                /* k=166. */
    li      $s6,3
    li      $t0,SOW_RECENT_DELAY
    bne     $a1,$t0,.Lguard_first
     nop
    li      $s5,11                /* k=1. */
    move    $s6,$zero
.Lguard_first:
    lw      $s1,4($t9)
    or      $s1,$s1,$zero
    mfc0    $s4,$9
    lw      $t0,SOW_REFERENCE($a0)
    subu    $t0,$s4,$t0
    li      $t1,SOW_FIRST_GUARD_LIMIT
    sltu    $t0,$t1,$t0
    bnez    $t0,.Lguard_lost
     nop
    move    $t4,$zero             /* Consecutive prompt intervals. */
    li      $t5,-PXR_LIMIT         /* No observed deferral yet. */
    li      $t6,PXR_LIMIT
.Lguard_step:
    move    $s3,$s4
    lw      $s1,4($t9)
    or      $s1,$s1,$zero
    mfc0    $s4,$9
    subu    $t0,$s4,$s3
    addiu   $t0,$t0,-(31*SIR_PERIOD_COUNT-2)
    sltiu   $t1,$t0,5
    bnez    $t1,.Lguard_prompt
     addiu  $t6,$t6,-1
    addiu   $t0,$t0,-SIR_PERIOD_COUNT
    sltiu   $t1,$t0,5
    bnez    $t1,.Lguard_deferred
     addiu  $t0,$t0,-SIR_PERIOD_COUNT
    sltiu   $t1,$t0,5
    beqz    $t1,.Lguard_lost
     nop
.Lguard_deferred:
    move    $t5,$zero
    b       .Lguard_match
     move   $t4,$zero
.Lguard_prompt:
    addiu   $t4,$t4,1
    addiu   $t5,$t5,1
.Lguard_match:
    sltu    $t1,$t4,$s5
    beqz    $t1,.Lguard_bank
     nop
    bne     $t5,$s6,.Lguard_next
     nop
.Lguard_bank:
    subu    $t0,$s4,$s2
    addu    $t0,$t0,$a1
    addiu   $t0,$t0,4
    sll     $t1,$t0,1
    addu    $t0,$t0,$t1
    sll     $t0,$t0,1
    li      $t1,SOW_GUARD_BANK_PERIOD
    divu    $zero,$t0,$t1
    mfhi    $t0
    addiu   $t0,$t0,-(SOW_GUARD_MIN_AGE+SOW_GUARD_MARGIN)*PXR_BANK_SCALE
    sltu    $t1,$t0,$s7
    bnez    $t1,.Lguard_acquired
     nop
.Lguard_next:
    bnez    $t6,.Lguard_step
     nop
.Lguard_lost:
    b       .Lreturn
     move   $v0,$zero
.Lguard_acquired:
    b       .Lgate
     move   $s2,$s4
    .org si_owner_restore_lead+SOW_PREFIX
/* a0 = output, a1 = Count delay from the dependent guard read,
   a2 = upper Count of the BANK bracket,
   a3 = width of the permitted projected window, in sixths of Count.
   SI_DRAM is already set and the preceding direct write is acknowledged.
   The entire copied path is warmed again for each arm. All live state
   from the closing PIF read through ACK stays in registers. */
si_owner_restore_image:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    /* The installer invalidates the destination. Fill every line in
       the fixed cached copy before observing the PIF reference. */
    li      $t0,ACCU_SCRATCH_BASE + ACCU_SI_STREAM_CODE_OFFSET
    addiu   $t1,$t0,si_owner_restore_main_end-si_owner_restore_image
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     move   $s2,$a2

    move    $s7,$a3
    lui     $a2,0xa480
    lui     $a3,0xa430
    li      $t9,0xbfc007c0
    li      $t8,0x1fc007c0
    lw      $t0,24($a2)
    lw      $t1,8($a3)
    b       .Lprepare_guard
     sw     $t0,SOW_BEFORE($a0)
    .space  12                    /* Preserve the timed gate and offer PCs. */
.Lgate:
    mfc0    $t0,$9
    subu    $t0,$t0,$s2
    sltu    $t0,$t0,$a1
    bnez    $t0,.Lgate
     nop
    mfc0    $s3,$9
    sw      $t8,16($a2)
    sync
    mfc0    $s4,$9

    /* Separate SI_STATUS and raw MI.SI brackets. Save the first
       poll in registers too, so a DMA that never asserts busy
       cannot pass and the first visit follows the same path. */
    mfc0    $s5,$9
    lw      $s6,24($a2)
    lw      $s7,8($a3)
    mfc0    $t8,$9
    move    $t4,$s5                /* Last busy status lower bound. */
    move    $t6,$s5                /* Last clear MI.SI lower bound. */
    move    $t5,$zero
    move    $t7,$zero
    /* Use flags instead of absolute timestamp sentinels at rollover. */
    move    $v1,$zero
    b       .Lquiet_poll
     nop
    .balign 32
si_owner_restore_poll:
    mfc0    $t0,$9
    lw      $t1,24($a2)
    mfc0    $t2,$9
    lw      $t3,8($a3)
    mfc0    $t9,$9
    /* Before either edge, keep the common poll short. Take an extra
       MI sample between SI samples so the history comparison does not
       lose a serial-clock contrast to the alternating register reads. */
    andi    $t3,$t3,2
    andi    $v0,$t1,3
    beqz    $v0,.Ledges
     or     $v0,$t3,$v1
    bnez    $v0,.Ledges
     nop
    move    $t4,$t0
    move    $t6,$t2
    mfc0    $t2,$9
    lw      $t3,8($a3)
    andi    $t3,$t3,2
    mfc0    $t9,$9
    beqz    $t3,.Lfast_clear
     nop
    move    $t7,$t9
    b       .Ldeadline
     ori    $v1,$v1,2
.Lfast_clear:
    b       .Ldeadline
     move   $t6,$t2
.Ledges:
    andi    $v0,$v1,1
    bnez    $v0,.Lmi
     andi   $v0,$t1,3
    bnez    $v0,.Lbusy
     nop
    move    $t5,$t2
    b       .Lmi
     ori    $v1,$v1,1
.Lbusy:
    move    $t4,$t0
.Lmi:
    andi    $v0,$v1,2
    bnez    $v0,.Lcomplete
     andi   $t3,$t3,2
    beqz    $t3,.Lclear
     nop
    move    $t7,$t9
    b       .Lcomplete
     ori    $v1,$v1,2
.Lclear:
    move    $t6,$t2
.Lcomplete:
    xori    $v0,$v1,3
    bnez    $v0,.Ldeadline
     andi   $t1,$t1,3
    bnez    $t1,.Ldeadline
     nop
    bnez    $t3,.Lack
     nop
.Ldeadline:
    subu    $v0,$t9,$s3
    sltu    $v0,$v0,$a1
    bnez    $v0,si_owner_restore_poll
     nop
    b       .Lpublish
     move   $v0,$zero

.Lack:
    mfc0    $t0,$9
    sw      $zero,24($a2)
    sync
    lw      $t1,24($a2)
    lw      $t2,8($a3)
    mfc0    $t3,$9
    sw      $t0,SOW_ACK($a0)
    sw      $t3,SOW_ACK+4($a0)
    sw      $t1,SOW_ACK+8($a0)
    sw      $t2,SOW_ACK+12($a0)
    li      $v0,1
.Lpublish:
    sw      $s0,SOW_WORDS($a0)
    sw      $s1,SOW_WORDS+4($a0)
    sw      $s2,SOW_REFERENCE($a0)
    sw      $s3,SOW_ISSUE($a0)
    sw      $s4,SOW_ISSUE+4($a0)
    sw      $s5,SOW_FIRST($a0)
    sw      $t8,SOW_FIRST+4($a0)
    sw      $s6,SOW_FIRST+8($a0)
    sw      $s7,SOW_FIRST+12($a0)
    sw      $t4,SOW_IDLE($a0)
    sw      $t5,SOW_IDLE+4($a0)
    sw      $t6,SOW_IRQ($a0)
    sw      $t7,SOW_IRQ+4($a0)
.Lreturn:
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

.Lquiet_poll:
    /* The initial poll checks BUSY. Leave the register bus idle for the
       body of the transfer, then resume both observers before the
       earliest graded edge. Both waits are relative to the offer. */
    li      $t0,SOW_RECENT_DELAY
    bne     $a1,$t0,.Lwait_poll
     li     $v0,2144
    li      $v0,2480
.Lwait_poll:
    mfc0    $t0,$9
    subu    $t0,$t0,$s3
    sltu    $t0,$t0,$v0
    bnez    $t0,.Lwait_poll
     nop
    b       si_owner_restore_poll
     lui    $a1,2                 /* 131072 Count timeout. */

.Lprepare_guard:
    sw      $t1,SOW_BEFORE+4($a0)
    b       .Lguard_train
     lw     $s0,0($t9)
    .balign 32
si_owner_restore_main_end:

/* Recent adjacent predecessor. a0 is the cached report, a1 is the
   absolute BANK-relative gate, and a2/a3 are the two direct words.
   The caller stages the gate a full refresh period ahead so the
   I-cache fills finish before the offer. Both the first poll and the
   usual ACK path stay in this warmed image. */
si_owner_recent_adjacent:
    li      $t0,ACCU_SCRATCH_BASE+ACCU_SI_STREAM_CODE_OFFSET
    addiu   $t0,$t0,si_owner_recent_adjacent-si_owner_restore_image
    addiu   $t1,$t0,si_owner_restore_end-si_owner_recent_adjacent
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    /* Finish the report fills before the predecessor or its ACK. */
    lw      $t0,0($a0)
    lw      $t0,16($a0)
    lw      $t0,32($a0)
    lw      $t0,48($a0)
    lui     $t8,0xa480
    lui     $v1,0xa430
    li      $t9,0xbfc007c0
2:  mfc0    $t0,$9
    subu    $v0,$t0,$a1
    bltz    $v0,2b
     nop
    sltiu   $v0,$v0,16
    beqz    $v0,.Ladj_late
     nop
    sw      $a2,0($t9)
    lw      $t1,24($t8)
    sw      $a3,4($t9)
    lw      $t2,0($t9)
    lw      $t3,24($t8)
    mfc0    $t4,$9
    mfc0    $t5,$9
    lw      $t6,24($t8)
    lw      $t7,8($v1)
    mfc0    $k0,$9
    andi    $a2,$t6,3
    bnez    $a2,.Ladj_publish
     move   $v0,$zero
    andi    $a2,$t7,2
    beqz    $a2,.Ladj_publish
     nop
    /* Retain the recent path's nominal ACK age independently of
       caller layout. The first pending sample is retained separately. */
3:  mfc0    $a2,$9
    subu    $a3,$a2,$t5
    sltiu   $a3,$a3,SOW_ADJ_ACK_AGE
    bnez    $a3,3b
     nop
    sw      $zero,24($t8)
    sync
    lw      $a3,24($t8)
    lw      $k1,8($v1)
    mfc0    $t9,$9
    subu    $a2,$a2,$a1
    subu    $t9,$t9,$a1
    sw      $a2,SOW_ADJ_ACK($a0)
    sw      $t9,SOW_ADJ_ACK+4($a0)
    sw      $a3,SOW_ADJ_ACK+8($a0)
    sw      $k1,SOW_ADJ_ACK+12($a0)
    li      $v0,1
.Ladj_publish:
    subu    $t0,$t0,$a1
    subu    $t4,$t4,$a1
    subu    $t5,$t5,$a1
    subu    $k0,$k0,$a1
    sw      $t0,SOW_ADJ_OPEN($a0)
    sw      $t4,SOW_ADJ_CLOSE($a0)
    sw      $t1,SOW_ADJ_DATA($a0)
    sw      $t2,SOW_ADJ_DATA+4($a0)
    sw      $t3,SOW_ADJ_DATA+8($a0)
    sw      $t5,SOW_ADJ_FIRST($a0)
    sw      $k0,SOW_ADJ_FIRST+4($a0)
    sw      $t6,SOW_ADJ_FIRST+8($a0)
    jr      $ra
     sw     $t7,SOW_ADJ_FIRST+12($a0)
.Ladj_late:
    jr      $ra
     li     $v0,-1
    .balign 32
si_owner_restore_end:
