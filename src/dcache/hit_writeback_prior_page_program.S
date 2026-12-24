#include "hit_writeback_prior_page_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.hit_writeback_prior_page,"a",@progbits
    .balign 32
    .globl hwp_image,hwp_end,hwp_sync,hwp_gap,hwp_read,hwp_load
    .globl hwp_warm_end,hwp_enter,hwp_after_load,mwr_gate,mwr_phase,mwr_close,mwr_end

    .macro probe slot, base
    cache   0x19,\slot*HWP_STEP(\base)
    or      $zero,$zero,$zero
    b       .Lnext\@
     nop
.Lnext\@:
    .endm

hwp_image:
    daddiu  $sp,$sp,-96
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,72($sp)
    sw      $t1,76($sp)
    move    $s0,$a0
    lw      $s1,HWP_PLAN_PRIMARY($a1)
    lw      $s2,HWP_PLAN_EARLY($a1)
    lw      $s3,HWP_PLAN_DIRTY($a1)
    lw      $s4,HWP_PLAN_LEAD($a1)
    lw      $s5,HWP_PLAN_GAP($a1)
    lw      $s6,HWP_PLAN_READ($a1)
    lui     $s7,0x2000
    or      $s7,$s7,$s1
    addiu   $s7,$s7,HWP_LAST*HWP_STEP

    /* Only the early index can contain a line from the other page.
       All subsequent pre/post tag reads use the original indices. */
    move    $t0,$s1
    ori     $t2,$zero,HWP_SLOTS
    li      $t4,HCM_DIRTY_WORD
1:  cache   0x01,0($t0)
    addiu   $t3,$t2,-(HWP_SLOTS-HWP_EARLY)
    bnez    $t3,2f
     move   $t1,$t0
    addiu   $t1,$s2,HWP_EARLY*HWP_STEP
2:  lw      $t5,0($t1)
    andi    $t3,$s3,1
    beqz    $t3,3f
     srl    $s3,$s3,1
    sw      $t4,0($t1)
3:  addiu   $t2,$t2,-1
    bnez    $t2,1b
     addiu  $t0,$t0,HWP_STEP
    bal     .Ltags
     addiu  $t6,$s0,HWP_PRE

    li      $t0,HCM_CODE
hwp_warm_end:
    addiu   $t1,$t0,hwp_end-hwp_image
4:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,4b
     nop

    lui     $a3,0xa470
    addiu   $a3,$a3,16
    lui     $t6,1
    mfc0    $t0,$9
    lw      $t1,0($a3)
    addiu   $t7,$t0,20000
.Ledge:
    mfc0    $t4,$9
    lw      $t3,0($a3)
    mfc0    $t2,$9
    xor     $t5,$t1,$t3
    and     $t5,$t5,$t3
    and     $t5,$t5,$t6
    bnez    $t5,.Lgate
     subu   $t5,$t2,$t7
    move    $t0,$t4
    bltz    $t5,.Ledge
     move   $t1,$t3
    /* Even a missing BANK edge leaves a diagnostic access packet. */
    move    $t3,$zero
.Lgate:
    addu    $t4,$t2,$s4
5:  mfc0    $t5,$9
    subu    $t5,$t5,$t4
    bltz    $t5,5b
     nop
hwp_enter:
    b       .Lopen
     nop

    .org hwp_image+HWP_SLOT-4
.Lopen:
    mfc0    $t5,$9
    /* Four retired slots per probe. The pointer register of slot 16
       is the only operand that can name another physical page. */
    .irp i,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    probe \i,$s1
    .endr
    probe HWP_EARLY,$s2
    .irp i,17,18,19,20,21,22,23,24
    probe \i,$s1
    .endr

    mfc0    $t7,$9
hwp_sync:
    sync
    mfc0    $t8,$9
hwp_gap:
    beqz    $s5,.Lread
     nop
    .rept HWP_GAP_SLOTS
    addu    $a0,$a0,$zero
    .endr
.Lread:
hwp_read:
    mfc0    $t9,$9
hwp_load:
    lw      $v0,0($s6)
    or      $v0,$v0,$zero
    mfc0    $v1,$9
hwp_after_load:
    lw      $a0,0($a3)
    lw      $a1,0($s7)
    or      $a1,$a1,$zero
    mfc0    $a2,$9

.Lreport:
    sw      $t0,HWP_EDGE+0($s0)
    sw      $t2,HWP_EDGE+4($s0)
    sw      $t3,HWP_EDGE+8($s0)
    sw      $t1,HWP_PRIOR_RI($s0)
    sw      $a0,HWP_FINAL_RI($s0)
    sw      $t4,HWP_GATE($s0)
    sw      $t5,HWP_OPEN($s0)
    sw      $t7,HWP_ISSUE($s0)
    sw      $t8,HWP_SYNC($s0)
    sw      $t9,HWP_READ_OPEN($s0)
    sw      $v1,HWP_READ_CLOSE($s0)
    sw      $v0,HWP_READ_VALUE($s0)
    sw      $a2,HWP_WIT_CLOSE($s0)
    sw      $a1,HWP_WIT_VALUE($s0)
    bal     .Ltags
     addiu  $t6,$s0,HWP_POST

    /* Discard scratch-only dirty sham data before restoring the frame. */
    mtc0    $zero,$28
    mtc0    $zero,$29
    move    $t0,$s1
    ori     $t1,$zero,HWP_SLOTS
6:  cache   0x09,0($t0)
    addiu   $t1,$t1,-1
    bnez    $t1,6b
     addiu  $t0,$t0,HWP_STEP
    lw      $t0,72($sp)
    lw      $t1,76($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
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
     daddiu $sp,$sp,96

.Ltags:
    move    $t0,$s1
    ori     $t1,$zero,HWP_SLOTS
7:  cache   0x05,0($t0)
    nop
    nop
    nop
    mfc0    $t2,$28
    sw      $t2,0($t6)
    addiu   $t6,$t6,4
    addiu   $t1,$t1,-1
    bnez    $t1,7b
     addiu  $t0,$t0,HWP_STEP
    jr      $ra
     nop
    .balign 32
hwp_end:

    /* The sibling copies this suffix and redirects only its own image.
       Two opening reads lead into the original third stamp and CACHE
       train. The shared gate uses the guarded DPC origin from the plan. */
mwr_gate:
    move    $a1,$t3
    move    $s4,$t4
    move    $a2,$a3
mwr_phase:
    ori     $a3,$zero,0
    lui     $t9,(HCM_CODE >> 16)
    ori     $t9,$t9,(HCM_CODE & 0xffff)+.Lmwr_runway-hwp_image+20
    accu_count_phase_jump $s5
.Lmwr_runway:
    .rept 5
    nop
    .endr
    b       .Lmwr_open
     nop
.Lmwr_open:
    mfc0    $s5,$9
    nop
    nop
    mfc0    $s3,$9
    move    $t3,$a1
    move    $t4,$s4
    b       .Lopen
     move   $a3,$a2

mwr_close:
    /* The branch and delay slot precede this read by three clocks
       from the original closing stamp. No device read can stall it. */
    mfc0    $t6,$9
    nop
    nop
    mfc0    $s2,$9
    lw      $a0,0($a3)
    lw      $a1,0($s7)
    or      $a1,$a1,$zero
    mfc0    $s7,$9
    sw      $s5,MWR_OPEN0($s0)
    sw      $s3,MWR_OPEN1($s0)
    sw      $a2,MWR_ISSUE1($s0)
    sw      $t6,MWR_CLOSE1($s0)
    sw      $s2,MWR_CLOSE2($s0)
    b       .Lreport
     move   $a2,$s7
    .balign 32
mwr_end:
    .set pop
