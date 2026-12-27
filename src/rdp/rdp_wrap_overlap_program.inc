#include "rdp_wrap_overlap_layout.h"

    /* All timed code is copied with the launch and sampler. Store traces
       only in the warmed ledger. The stack is used before the beam gate
       and after both devices have retired. */
    .balign 32
    .globl swr_image
swr_image:
    addiu   $sp,$sp,-64
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    move    $s0,$a0
    move    $s1,$a3
    move    $t0,$a0
    addiu   $t1,$a0,SWR_TRACE_BYTES
1:  lw      $zero,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,1b
     nop
    swd_launch .Lswr_launch, SWR_IMAGE_BYTES, 1
    swd_read .Lswr_sample

    .macro swr_save offset
    .irp word,0,4,8,12,16,20,24,28,32,36,40,44
    lw      $t0,SWR_SAMPLE+\word($s0)
    sw      $t0,\offset+\word($s0)
    .endr
    .endm

    .macro swr_mark mask, index
    andi    $t0,$t4,\mask
    beqz    $t0,.Lswr_skip\@
     andi   $t0,$s4,1<<\index
    bnez    $t0,.Lswr_skip\@
     nop
    sw      $s5,SWR_MARKERS+8*\index($s0)
    sw      $s3,SWR_MARKERS+8*\index+4($s0)
    ori     $s4,$s4,1<<\index
.Lswr_skip\@:
    .endm

.Lswr_observe:
    /* VR4300 UM §6.3.3 gives the free-running half-rate Count.
       Deadlines use the release stamp, independent of each cut's cost. */
    move    $s2,$t7             /* Cut deadlines from the release close. */
    move    $s6,$t7
    move    $s5,$t6             /* Previous cut opening for SP edges. */
    move    $s4,$zero
    lw      $t0,SWD_LAUNCH_OFFER($s0)
    sw      $t0,SWR_CURRENT_EDGE($s0)
    sw      $t0,SWR_DP_EDGE($s0)
    sw      $t6,SWR_BUSY_CLEAR($s0)
1:  move    $a1,$s2
    bal     .Lswr_sample
     addiu  $a0,$s0,SWR_SAMPLE
    lw      $s3,SWR_SAMPLE+4($s0)
    andi    $t0,$s4,SWR_FIRST_CUT
    bnez    $t0,2f
     nop
    swr_save SWR_FIRST
    ori     $s4,$s4,SWR_FIRST_CUT
2:  lw      $t4,SWR_SAMPLE+40($s0)
    swr_mark 0x80,0
    swr_mark 0x100,1
    swr_mark 0x200,2
    swr_mark 0x400,3

    /* Publish the first terminal CURRENT and the first raw MI.DP
       independently. In both arms, the SIG4 store follows the full
       positive MI.DP sample and precedes the next observation. */
    andi    $t0,$s4,SWR_FETCHED
    bnez    $t0,4f
     lui    $t2,%hi(SWD_END)
    addiu   $t2,$t2,%lo(SWD_END)
    lw      $t1,SWR_SAMPLE+16($s0)
    bne     $t1,$t2,3f
     nop
    sw      $s3,SWR_CURRENT_EDGE+4($s0)
    swr_save SWR_CURRENT
    b       4f
     ori    $s4,$s4,SWR_FETCHED
3:  lw      $t0,SWR_SAMPLE($s0)
    sw      $t0,SWR_CURRENT_EDGE($s0)
4:  andi    $t0,$s4,SWR_IRQ
    bnez    $t0,6f
     nop
    lw      $t1,SWR_SAMPLE+20($s0)
    andi    $t1,$t1,0x20
    beqz    $t1,5f
     nop
    sw      $s3,SWR_DP_EDGE+4($s0)
    swr_save SWR_DP
    lui     $t2,0xa404
    lui     $t1,%hi(SWR_SET_SIG4)
    mfc0    $t0,$9
    sw      $t1,16($t2)
    sync
    mfc0    $t2,$9
    sw      $t0,SWR_GATE($s0)
    sw      $t2,SWR_GATE+4($s0)
    b       6f
     ori    $s4,$s4,SWR_IRQ
5:  lw      $t0,SWR_SAMPLE($s0)
    sw      $t0,SWR_DP_EDGE($s0)

    /* Validate both SP cursor reads and the intervening local cursor.
       A wrapping source gap is not counted as transferred payload. */
6:  lw      $t0,SWR_SAMPLE+8($s0)
    and     $t1,$t4,$t0
    andi    $t1,$t1,4
    beqz    $t1,8f
     lui    $t1,%hi(SWR_LONG_BEGIN)
    lw      $t2,SWR_SAMPLE+24($s0)
    lw      $t3,SWR_SAMPLE+32($s0)
    subu    $t2,$t2,$t1
    subu    $t3,$t3,$t1
    lui     $t1,%hi(SWR_LONG_END-SWR_LONG_BEGIN)
    addiu   $t1,$t1,%lo(SWR_LONG_END-SWR_LONG_BEGIN)
    sltu    $t1,$t3,$t1
    beqz    $t1,9f
     sltu   $t1,$t3,$t2
    bnez    $t1,9f
     ori    $t1,$zero,SWR_ROW_STRIDE
    divu    $zero,$t2,$t1
    mflo    $t5
    mfhi    $t2
    divu    $zero,$t3,$t1
    mflo    $t6
    mfhi    $t3
    or      $t1,$t2,$t3
    andi    $t1,$t1,7
    bnez    $t1,9f
     sltiu  $t1,$t2,4097
    beqz    $t1,9f
     sltiu  $t1,$t3,4097
    beqz    $t1,9f
     lw     $t1,SWR_SAMPLE+28($s0)
    andi    $t7,$t1,0xf007
    bnez    $t7,9f
     subu   $t1,$t1,$t2
    andi    $t1,$t1,0xfff
    subu    $t6,$t6,$t5
    sll     $t6,$t6,12
    addu    $t3,$t3,$t6
    subu    $t3,$t3,$t2
    sltu    $t1,$t3,$t1
    bnez    $t1,9f
     andi   $t1,$s4,SWR_BUSY
    bnez    $t1,7f
     nop
    swr_save SWR_BUSY_FIRST
    ori     $s4,$s4,SWR_BUSY
7:  swr_save SWR_BUSY_TAIL
    lw      $t0,SWR_SAMPLE($s0)
    b       9f
     sw     $t0,SWR_BUSY_CLEAR($s0)
8:  or      $t1,$t4,$t0
    andi    $t1,$t1,4
    bnez    $t1,9f
     andi   $t1,$t4,0x400
    beqz    $t1,9f
     andi   $t1,$s4,SWR_IDLE
    bnez    $t1,9f
     lui    $t2,%hi(SWR_LONG_END)
    addiu   $t2,$t2,%lo(SWR_LONG_END)
    lw      $t1,SWR_SAMPLE+24($s0)
    bne     $t1,$t2,9f
     lw     $t1,SWR_SAMPLE+32($s0)
    bne     $t1,$t2,9f
     nop
    sw      $s3,SWR_BUSY_CLEAR+4($s0)
    ori     $s4,$s4,SWR_IDLE
9:  andi    $t0,$s4,SWR_FETCHED|SWR_IRQ|SWR_IDLE
    ori     $t1,$zero,SWR_FETCHED|SWR_IRQ|SWR_IDLE
    bne     $t0,$t1,10f
     andi   $t0,$t4,15
    ori     $t1,$zero,3
    beq     $t0,$t1,11f
     nop
10: subu    $t0,$s3,$s6
    lui     $t1,%hi(SWR_TIMEOUT)
    addiu   $t1,$t1,%lo(SWR_TIMEOUT)
    sltu    $t0,$t0,$t1
    lw      $s5,SWR_SAMPLE($s0)
    bnez    $t0,1b
     addiu  $s2,$s2,SWR_POLL_TICKS
    b       12f
     nop
11: ori     $s4,$s4,SWR_COMPLETE
12: swr_save SWR_TERMINAL
    sw      $s4,SWR_EVENTS($s0)
.Lswr_return:
    ld      $s6,56($sp)
    ld      $s5,48($sp)
    ld      $s4,40($sp)
    ld      $s3,32($sp)
    ld      $s2,24($sp)
    ld      $s1,16($sp)
    ld      $s0,8($sp)
    ld      $ra,0($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .org swr_image+SWR_IMAGE_BYTES
