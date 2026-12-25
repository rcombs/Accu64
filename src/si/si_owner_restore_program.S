#include "si_owner_restore_layout.h"
#include "rdram_fixtures.h"

    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.4.si_owner_restore,"a",@progbits
    .balign 32
    .globl si_owner_restore_image,si_owner_restore_poll,si_owner_restore_end
/* a0 = output, a1 = Count delay from the dependent guard read,
   a2 = absolute Count for the settled guard LW.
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
    addiu   $t1,$t0,si_owner_restore_end-si_owner_restore_image
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     move   $s2,$a2

    lui     $a2,0xa480
    lui     $a3,0xa430
    li      $t9,0xbfc007c0
    li      $t8,0x1fc007c0
    lw      $t0,24($a2)
    lw      $t1,8($a3)
    b       .Lprepare_guard
     sw     $t0,SOW_BEFORE($a0)
    nop                            /* Preserve the final guard and offer PCs. */
.Lguard:
    lw      $s1,4($t9)
    or      $s1,$s1,$zero
    /* VR4300 UM §6.3.3. The dependent PIF guard read closes on the
       serial return cadence, which is the origin of both delays. */
    mfc0    $s2,$9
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
    lw      $s0,0($t9)
    li      $t0,SOW_RECENT_DELAY
    beq     $a1,$t0,.Lguard
     nop
.Lwait_guard:
    mfc0    $t0,$9
    subu    $t0,$t0,$s2
    bltz    $t0,.Lwait_guard
     nop
    b       .Lguard
     nop
    .balign 32
si_owner_restore_end:
