#include "si_direct_write_pair_layout.h"
#include "si_loop_release_layout.h"
#include "si_serial_phase.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.si_direct_write_pair,"a",@progbits
    .macro dwp_program prefix, fixed_mi
    .balign 32
    .globl \prefix\()_worker, \prefix\()_worker_end, \prefix\()_first_store, \prefix\()_second_slot
    .globl \prefix\()_pre_status, \prefix\()_poll_status
\prefix\()_worker:
    daddiu  $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    li      $t0,DWP_WORKER
    addiu   $t1,$t0,\prefix\()_worker_end-\prefix\()_worker
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    /* Every line used by the in-aperture ledger is resident and dirty.
       Reuse existing zero words before the phase reference. */
    .irp off,0,16,32,48,64,80,96,112,128,144,160,176,DWP_PLAN_LEAD
    lw      $t0,\off($a0)
    nop
    sw      $t0,\off($a0)
    .endr
    mfc0    $t3,$9
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t3
    sltiu   $t0,$t0,8192
    bnez    $t0,1b
     nop
    sru_refresh_poll
    beqz    $v1,.Lbad\@
     nop
    sw      $v0,DWP_EDGE($a0)
    sw      $t7,DWP_EDGE+4($a0)
    lw      $t0,16($t9)
    nop
    sw      $t0,DWP_BANK($a0)
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t7
    sltiu   $t0,$t0,160
    bnez    $t0,1b
     nop
    li      $s0,SLR_STATUS
    li      $s1,0xa4300008
    li      $s2,SLR_PIF
    lw      $s3,DWP_TAG1($a0)
    lw      $s4,DWP_TAG2($a0)
    lw      $s5,DWP_ARM($a0)
    lw      $s6,DWP_GAP($a0)
    lw      $s7,DWP_STAGGER($a0)
    sync

    /* #559's dependent ordinary word supplies the serial reference.
       VR4300 User's Manual §§6.3.3 and 12.5.4. */
    lw      $t0,12($s2)
    or      $t0,$t0,$zero
    si_count_taps $t4,$t5,$t6
    sw      $t0,DWP_MARKER($a0)
    si_save_count DWP_REF,$t4,$t5,$t6
    subu    $v1,$t5,$t4
    addiu   $v1,$v1,-1
    addu    $v1,$v1,$s7
    srl     $v0,$v1,1
    addu    $v0,$v0,$t4
    addiu   $v0,$v0,8400
    bal     .Lgate\@
     andi   $v1,$v1,1

    si_count_taps $t4,$t5,$t6
\prefix\()_first_store:
    sw      $s3,4($s2)
    mfc0    $t7,$9
    sw      $t7,DWP_AFTER_FIRST($a0)
    si_save_count DWP_FIRST,$t4,$t5,$t6
    mfc0    $t0,$9
    lw      $t1,0($s0)
    mfc0    $t2,$9
    sw      $t0,DWP_FIRST_STATUS($a0)
    sw      $t2,DWP_FIRST_STATUS+4($a0)
    sw      $t1,DWP_FIRST_STATUS+8($a0)
    .if \fixed_mi
    xori    $t9,$s5,DWP_ARM_SOLO
    sltu    $t9,$zero,$t9
    sll     $t9,$t9,1
    .endif
    subu    $s7,$t5,$t4
    addiu   $s7,$s7,-1
    addu    $s6,$s6,$t4
    lw      $t0,DWP_PLAN_LEAD($a0)
    nop
    subu    $v0,$s6,$t0
    bal     .Lgate\@
     move   $v1,$s7

    mfc0    $t0,$9
\prefix\()_pre_status:
    lw      $t1,0($s0)
    mfc0    $t2,$9
    .if \fixed_mi
    /* Gate MI independently of the moving SI tap. Keep the MI and
       ACK witnesses in registers through the second data slot so
       recording them consumes no time in the final issue aperture. */
    sw      $t0,DWP_PRE_STATUS($a0)
    sw      $t2,DWP_PRE_STATUS+4($a0)
    sw      $t1,DWP_PRE_STATUS+8($a0)
    andi    $t8,$t1,3
    addiu   $v0,$s6,-DWP_FIXED_MI_LEAD
    bal     .Lgate\@
     move   $v1,$s7
    mfc0    $t3,$9
    lw      $t4,0($s1)
    mfc0    $t5,$9
    bnez    $t8,.Ledge_hold\@
     andi   $t0,$t4,2
    bne     $t0,$t9,.Ledge_hold\@
     xori   $t0,$s5,DWP_ARM_FIRST
    beqz    $t0,.Ledge_hold\@
     nop
    mfc0    $t2,$9
    sw      $zero,0($s0)
    sync
    lw      $t7,0($s1)
    mfc0    $t8,$9
    andi    $t0,$t7,2
    bnez    $t0,.Lbad\@
     move   $v0,$s6
    bal     .Lgate\@
     move   $v1,$s7
    si_count_taps $t0,$t1,$t6
\prefix\()_second_slot:
    sw      $s4,8($s2)
    or      $s4,$s4,$zero
    mfc0    $t9,$9
    si_save_count DWP_SECOND,$t0,$t1,$t6
    sw      $t9,DWP_AFTER_SECOND($a0)
    sw      $s4,DWP_VALUE($a0)
    sw      $t3,DWP_PRE_MI($a0)
    sw      $t5,DWP_PRE_MI+4($a0)
    sw      $t4,DWP_PRE_MI+8($a0)
    sw      $t2,DWP_ACK($a0)
    sw      $t8,DWP_ACK+4($a0)
    sw      $t7,DWP_ACK_MI($a0)
    ori     $t0,$zero,1
    sw      $t0,DWP_ISSUED($a0)
    .else
    mfc0    $t3,$9
    lw      $t4,0($s1)
    mfc0    $t5,$9
    sw      $t0,DWP_PRE_STATUS($a0)
    sw      $t2,DWP_PRE_STATUS+4($a0)
    sw      $t1,DWP_PRE_STATUS+8($a0)
    sw      $t3,DWP_PRE_MI($a0)
    sw      $t5,DWP_PRE_MI+4($a0)
    sw      $t4,DWP_PRE_MI+8($a0)
    ori     $t5,$zero,DWP_ARM_FIRST
    beq     $s5,$t5,.Lbegin_first_poll\@
     andi   $t1,$t1,3
    bnez    $t1,.Lbegin_first_poll\@
     xori   $t0,$s5,DWP_ARM_SOLO
    sltu    $t0,$zero,$t0
    sll     $t0,$t0,1
    andi    $t4,$t4,2
    bne     $t0,$t4,.Lbegin_first_poll\@
     nop

    mfc0    $t0,$9
    sw      $zero,0($s0)
    sync
    lw      $t1,0($s1)
    mfc0    $t2,$9
    sw      $t0,DWP_ACK($a0)
    sw      $t2,DWP_ACK+4($a0)
    sw      $t1,DWP_ACK_MI($a0)
    andi    $t1,$t1,2
    bnez    $t1,.Lbad\@
     ori    $t2,$zero,1
    sw      $t2,DWP_ISSUED($a0)
    move    $v0,$s6
    bal     .Lgate\@
     move   $v1,$s7

    si_count_taps $t4,$t5,$t6
\prefix\()_second_slot:
    sw      $s4,8($s2)
    or      $s4,$s4,$zero
    mfc0    $t7,$9
    sw      $t7,DWP_AFTER_SECOND($a0)
    si_save_count DWP_SECOND,$t4,$t5,$t6
    sw      $s4,DWP_VALUE($a0)
    .endif
    ori     $t0,$zero,DWP_ARM_LOAD
    beq     $s5,$t0,.Lreturned\@
     nop
    b       .Lbegin_poll\@
     nop
    .if \fixed_mi
.Ledge_hold\@:
    sw      $t3,DWP_PRE_MI($a0)
    sw      $t5,DWP_PRE_MI+4($a0)
    sw      $t4,DWP_PRE_MI+8($a0)
    .endif
.Lbegin_first_poll\@:
    /* The second data slot stays untouched when admission is held.
       The same poll now witnesses the first write's own terminal. */
    lw      $t0,DWP_PRE_STATUS+8($a0)
    lw      $t1,DWP_PRE_STATUS($a0)
    andi    $t0,$t0,2
    beqz    $t0,1f
     nop
    sw      $t1,DWP_BUSY_LO($a0)
    b       2f
     nop
1:  lw      $t1,DWP_PRE_STATUS+4($a0)
    lw      $t0,DWP_FIRST_STATUS($a0)
    sw      $t1,DWP_IDLE_HI($a0)
    sw      $t0,DWP_BUSY_LO($a0)
2:  lw      $t0,DWP_PRE_MI+8($a0)
    lw      $t1,DWP_PRE_MI($a0)
    andi    $t0,$t0,2
    beqz    $t0,3f
     nop
    lw      $t1,DWP_PRE_MI+4($a0)
    nop
    sw      $t1,DWP_MI_HI($a0)
    b       .Lbegin_poll\@
     nop
3:  sw      $t1,DWP_MI_LO($a0)

.Lbegin_poll\@:
    move    $t6,$zero
    lw      $t8,DWP_IDLE_HI($a0)
    lw      $t9,DWP_MI_HI($a0)
    mfc0    $t7,$9
    .balign 32
.Lpoll\@:
    mfc0    $t0,$9
\prefix\()_poll_status:
    lw      $t1,0($s0)
    mfc0    $t2,$9
    mfc0    $t3,$9
    lw      $t4,0($s1)
    mfc0    $t5,$9
    bnez    $t6,1f
     nop
    sw      $t0,DWP_POLL_FIRST($a0)
    sw      $t2,DWP_POLL_FIRST+4($a0)
    sw      $t1,DWP_POLL_FIRST+8($a0)
1:  addiu   $t6,$t6,1
    ori     $k0,$zero,2
    bne     $t6,$k0,2f
     nop
    sw      $t0,DWP_POLL_SECOND($a0)
2:  andi    $k0,$t1,2
    bnez    $t8,4f
     nop
    beqz    $k0,3f
     nop
    b       4f
     sw     $t0,DWP_BUSY_LO($a0)
3:  lw      $k1,DWP_BUSY_LO($a0)
    andi    $k0,$t4,2
    or      $k1,$k1,$k0
    beqz    $k1,4f
     nop
    move    $t8,$t2
4:  bnez    $t9,6f
     andi   $k0,$t4,2
    bnez    $k0,5f
     nop
    b       6f
     sw     $t3,DWP_MI_LO($a0)
5:  move    $t9,$t5
6:  beqz    $t8,7f
     nop
    bnez    $t9,8f
     nop
7:  subu    $k0,$t5,$t7
    sltiu   $k0,$k0,12000
    bnez    $k0,.Lpoll\@
     nop
8:  sw      $t8,DWP_IDLE_HI($a0)
    sw      $t9,DWP_MI_HI($a0)
    sw      $t1,DWP_TAIL_STATUS($a0)
    sw      $t4,DWP_TAIL_MI($a0)
    sw      $t6,DWP_POLLS($a0)
.Lreturned\@:
    b       .Lreturn\@
     move   $v0,$zero
.Lgate\@:
    si_gate_count .Lbad\@
.Lbad\@:
    ori     $v0,$zero,1
.Lreturn\@:
    ld      $s7,64($sp)
    ld      $s6,56($sp)
    ld      $s5,48($sp)
    ld      $s4,40($sp)
    ld      $s3,32($sp)
    ld      $s2,24($sp)
    ld      $s1,16($sp)
    ld      $s0,8($sp)
    ld      $ra,0($sp)
    jr      $ra
     daddiu $sp,$sp,80
    .balign 32
\prefix\()_worker_end:

    .endm

    dwp_program dwp, 0
    dwp_program dwp_edge, 1

    .globl dwp_load
dwp_load:
    lw      $s4,8($s2)
    .set pop
