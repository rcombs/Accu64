#include "dp_vi_dispatch_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_dvo_handler, accu_dvo_handler_end, accu_dvo_dispatch
    .globl accu_dvo_runner, accu_dvo_runner_end, accu_dvo_offer, accu_dvo_return, accu_dvo_post, accu_dvo_post_end
#include "vi/vi_irq_context.inc"

accu_dvo_handler:
    /* Both sources enter through the same Count-stamped vector. */
    lw      $k0,DVO_ENTRIES($s0)
    sltiu   $k0,$k0,2
    beqz    $k0,.Lextra
     nop
    sw      $k1,DVO_R_ENTRY($s3)
    context sd
    mfc0    $k1,$9
    sw      $k1,DVO_R_SAVED($s3)
    b       accu_dvo_dispatch
     nop

    .balign 32
accu_dvo_dispatch:
    mfc0    $k1,$9
    sw      $k1,DVO_R_DISPATCH($s3)
    mfc0    $s4,$14
    mfc0    $t0,$13
    mfc0    $t1,$12
    sw      $s4,DVO_R_EPC($s3)
    sw      $t0,DVO_R_CAUSE($s3)
    sw      $t1,DVO_R_STATUS($s3)
    lui     $t7,0xa430
    lui     $t8,0xa440
    mfc0    $t0,$9
    lw      $t1,8($t7)
    mfc0    $t2,$9
    sw      $t0,DVO_R_MI_LO($s3)
    sw      $t1,DVO_R_MI($s3)
    sw      $t2,DVO_R_MI_HI($s3)
    lw      $t3,16($t8)
    sw      $t3,DVO_R_BEAM($s3)
    lw      $t2,DVO_ALLOWED($s0)
    and     $t2,$t1,$t2
    andi    $t3,$t2,DVO_MI_VI
    bnez    $t3,.Lack_vi
     nop
    andi    $t3,$t2,DVO_MI_DP
    beqz    $t3,.Lacked
     ori    $t4,$zero,0x800
    mfc0    $t0,$9
    sw      $t4,0($t7)
    b       .Lcommit_ack
     nop
.Lack_vi:
    mfc0    $t0,$9
    sw      $zero,16($t8)
.Lcommit_ack:
    sync
    mfc0    $t2,$9
    sw      $t0,DVO_R_ACK_LO($s3)
    sw      $t2,DVO_R_ACK_HI($s3)
.Lacked:
    lw      $t0,8($t7)
    sw      $t0,DVO_R_ACK_MI($s3)
    sw      $t3,DVO_R_SOURCE($s3)
    mtc0    $s2,$14
    ori     $t0,$s1,2
    mtc0    $t0,$12
    context ld
    mfc0    $k1,$9
    sw      $k1,DVO_R_ERET($s3)
    eret
     nop
.Lextra:
    ori     $k0,$zero,4
    sw      $k0,DVO_STOP($s0)
    lw      $k0,DVO_EXIT_PC($s0)
    mtc0    $k0,$14
    ori     $k0,$s1,2
    mtc0    $k0,$12
    nop
    nop
    nop
    eret
     nop
    .balign 32,0
accu_dvo_handler_end:

accu_dvo_runner:
    addiu   $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    move    $s5,$sp
    li      $sp,VHC_FRAME
    move    $s0,$a0
    move    $s1,$a1
    addiu   $s3,$s0,DVO_ENTRIES_BASE
    ori     $s6,$s1,0x401
    bal     .Lpcs
     nop
.Lpcs:
    addiu   $s2,$ra,accu_dvo_return-.Lpcs
    addiu   $t0,$ra,accu_dvo_post-.Lpcs
    sw      $t0,DVO_POST_PC($s0)
    addiu   $t0,$ra,.Lexit-.Lpcs
    sw      $t0,DVO_EXIT_PC($s0)
    li      $t0,VHC_RUNNER
    addiu   $t1,$t0,accu_dvo_runner_end-accu_dvo_runner
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    li      $t0,0x80000180
    cache   0x14,0($t0)
    li      $t0,VHC_HANDLER
    addiu   $t1,$t0,accu_dvo_handler_end-accu_dvo_handler
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    addiu   $t1,$a2,accu_dvo_handler_end-accu_dvo_handler
3:  cache   0x14,0($a2)
    addiu   $a2,$a2,32
    bne     $a2,$t1,3b
     nop
    move    $t0,$sp
    addiu   $t1,$sp,16*VHC_REGS
4:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,4b
     nop
    addiu   $t1,$a3,16*VHC_REGS
5:  lw      $t2,0($a3)
    addiu   $a3,$a3,16
    bne     $a3,$t1,5b
     nop
    li      $t0,VHC_HANDLER
    cache   0x04,0($t0)
    nop
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,DVO_I_TAG($s0)
    cache   0x05,0($sp)
    nop
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,DVO_D_TAG($s0)
    li      $t0,DVO_POST_DATA
    addiu   $t1,$t0,DVO_POST_LINES*16
6:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,6b
     nop
    move    $t0,$s0
    addiu   $t1,$s0,DVO_LIVE_BYTES
7:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    sltu    $t2,$t0,$t1
    bnez    $t2,7b
     nop

    lui     $t7,0xa440
    li      $t6,VHC_EDGE_LIMIT
    mfc0    $t5,$9
    mfc0    $t0,$9
    lw      $t2,16($t7)
.Lbeam:
    mfc0    $t1,$9
    lw      $t3,16($t7)
    mfc0    $t4,$9
    andi    $t8,$t2,0x3fe
    xori    $t8,$t8,DVO_ANCHOR-2
    bnez    $t8,.Lnext_beam
     andi   $t8,$t3,0x3fe
    xori    $t8,$t8,DVO_ANCHOR
    beqz    $t8,.Lanchored
     nop
.Lnext_beam:
    subu    $t8,$t4,$t5
    sltu    $t8,$t8,$t6
    move    $t2,$t3
    bnez    $t8,.Lbeam
     move   $t0,$t1
    b       .Lfail
     ori    $t0,$zero,1
.Lanchored:
    /* Previous matched sample tested DVO_ANCHOR-2. */
    sw      $t2,DVO_OLD_BEAM($s0)
    sw      $t3,DVO_BEAM($s0)
    sw      $t0,DVO_ANCHOR_LO($s0)
    sw      $t4,DVO_ANCHOR_HI($s0)
    lw      $t8,DVO_AGE($s0)
    addu    $t8,$t8,$t4
    li      $t9,DVO_LIMIT
    addu    $t9,$t9,$t4
    lw      $t0,DVO_RAW($s0)
    bnez    $t0,.Lraw
     nop
    lw      $t0,DVO_HOLD($s0)
    bnez    $t0,.Lwait_offer
     nop
    mfc0    $t0,$9
    sw      $t0,DVO_ENABLE($s0)
    mtc0    $s6,$12
    nop
    nop
    nop
.Lwait_offer:
    mfc0    $t0,$9
    subu    $t1,$t0,$t8
    bltz    $t1,.Lwait_offer
     nop
    bal     .Loffer
     nop
    lw      $t0,DVO_HOLD($s0)
    beqz    $t0,.Lforeground
     lui    $t7,0xa440
.Lhold:
    mfc0    $t0,$9
    lw      $t1,16($t7)
    mfc0    $t2,$9
    andi    $t1,$t1,0x3fe
    xori    $t1,$t1,DVO_LINE
    beqz    $t1,.Lrelease
     subu   $t3,$t2,$t9
    bltz    $t3,.Lhold
     nop
    b       .Lfail
     ori    $t0,$zero,2
.Lrelease:
    sw      $t0,DVO_HELD_LO($s0)
    sw      $t2,DVO_HELD_HI($s0)
    lui     $t7,0xa430
    lw      $t0,8($t7)
    sw      $t0,DVO_HELD_MI($s0)
    mfc0    $t0,$9
    sw      $t0,DVO_ENABLE($s0)
    mtc0    $s6,$12
    nop
    nop
    nop

    .balign 32
.Lforeground:
    lw      $t0,DVO_POST_CLOSE($s0)
    lw      $t1,DVO_SERVICED($s0)
    lw      $t2,DVO_EXPECTED($s0)
    beqz    $t0,.Lforeground_time
     nop
    beq     $t1,$t2,.Lexit
     nop
.Lforeground_time:
    mfc0    $t0,$9
    subu    $t0,$t0,$t9
    bltz    $t0,.Lforeground
     nop
    b       .Lfail
     ori    $t0,$zero,3

    /* Identical bracket for the submitted mapped range in both observers. */
.Loffer:
    lui     $t7,0xa410
    lw      $t1,DVO_END($s0)
    mfc0    $t0,$9
accu_dvo_offer:
    sw      $t1,4($t7)
    sync
    mfc0    $t1,$9
    sw      $t0,DVO_OFFER_LO($s0)
    jr      $ra
     sw     $t1,DVO_OFFER_HI($s0)

    .macro raw_mark bit,offset
    andi    $t5,$t3,\bit
    bnez    $t5,9f
     andi   $t5,$t2,\bit
    bnez    $t5,8f
     nop
    b       9f
     sw     $t0,\offset($s0)
8:  ori     $t3,$t3,\bit
    sw      $t0,\offset+4($s0)
    sw      $t1,\offset+8($s0)
    sw      $t2,\offset+12($s0)
9:
    .endm

.Lraw:
    move    $t3,$zero
.Lraw_loop:
    lw      $t6,DVO_OFFER_HI($s0)
    bnez    $t6,.Lraw_poll
     mfc0   $t0,$9
    subu    $t1,$t0,$t8
    bltz    $t1,.Lraw_poll
     nop
    bal     .Loffer
     nop
.Lraw_poll:
    lui     $t7,0xa430
    mfc0    $t0,$9
    lw      $t2,8($t7)
    mfc0    $t1,$9
    raw_mark DVO_MI_DP,DVO_RAW_DP
    raw_mark DVO_MI_VI,DVO_RAW_VI
    sw      $t3,DVO_RAW_SEEN($s0)
    lw      $t4,DVO_EXPECTED($s0)
    lw      $t6,DVO_OFFER_HI($s0)
    beqz    $t6,.Lraw_time
     nop
    beq     $t3,$t4,.Lexit
     nop
.Lraw_time:
    subu    $t0,$t1,$t9
    bltz    $t0,.Lraw_loop
     nop
    b       .Lfail
     ori    $t0,$zero,3

    /* First instruction after ERET. Interrupts are masked here so even
       a second pending source cannot erase this return witness. */
    .balign 32
accu_dvo_return:
    mfc0    $k0,$9
    sw      $k0,DVO_R_RETURN($s3)
    lw      $k1,DVO_R_SOURCE($s3)
    beqz    $k1,.Lbad_return
     nop
    lw      $k0,DVO_SERVICED($s0)
    and     $k0,$k0,$k1
    bnez    $k0,.Lbad_return
     nop
    lw      $k0,DVO_SERVICED($s0)
    or      $k0,$k0,$k1
    sw      $k0,DVO_SERVICED($s0)
    lw      $k0,DVO_ENTRIES($s0)
    addiu   $k0,$k0,1
    sw      $k0,DVO_ENTRIES($s0)
    addiu   $s3,$s3,DVO_RECORD_BYTES
    xori    $k1,$k1,DVO_MI_VI
    bnez    $k1,.Lresume
     move   $k1,$s4
    move    $s7,$s4
    lw      $k1,DVO_POST_PC($s0)
.Lresume:
    mtc0    $k1,$14
    ori     $k0,$s6,2
    mtc0    $k0,$12
    nop
    nop
    nop
    eret
     nop
.Lbad_return:
    ori     $t0,$zero,4
.Lfail:
    sw      $t0,DVO_STOP($s0)
.Lexit:
    mtc0    $s1,$12
    nop
    nop
    nop
    move    $sp,$s5
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    jr      $ra
     addiu  $sp,$sp,80

    /* Only a-registers are live in this foreground continuation. The
       common DP handler saves them before returning to the interrupted PC. */
    .balign 32
accu_dvo_post:
    mfc0    $a0,$9
    sw      $a0,DVO_POST_OPEN($s0)
    li      $a3,DVO_POST_DATA
    move    $a1,$zero
    ori     $a2,$zero,DVO_POST_ROUNDS
.Lpost_loop:
    .set post_line,0
    .rept DVO_POST_LINES
    lw      $a0,16*post_line($a3)
    addu    $a1,$a1,$a0
    .set post_line,post_line+1
    .endr
    addiu   $a2,$a2,-1
    bnez    $a2,.Lpost_loop
     nop
    mfc0    $a0,$9
    sw      $a1,DVO_POST_SUM($s0)
    sw      $a0,DVO_POST_CLOSE($s0)
    jr      $s7
     nop
accu_dvo_post_end:
    .balign 32,0
accu_dvo_runner_end:
    .set pop
