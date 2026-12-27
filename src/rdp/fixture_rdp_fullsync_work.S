#include "rdp_fullsync_work_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_fsw_handler, accu_fsw_handler_end
    .globl accu_fsw_runner, accu_fsw_runner_end, accu_fsw_offer, accu_fsw_work, accu_fsw_close

accu_fsw_handler:
    /* The vector's delay slot stamped Count. VR4300 manual §6.4.18
       describes the external interrupt and §§6.3.5–7 describe EXL, Cause and EPC.
       Leave the interrupted registers and EPC intact for ERET. */
    sw      $k1,FSW_IRQ_ENTRY($s0)
    mfc0    $k0,$13
    mfc0    $k1,$12
    sw      $k0,FSW_IRQ_CAUSE($s0)
    sw      $k1,FSW_IRQ_STATUS($s0)
    andi    $k0,$k0,0x7c
    bnez    $k0,.Labort
     mfc0   $k1,$14
    sw      $k1,FSW_IRQ_EPC($s0)
    lw      $k0,FSW_ENTRIES($s0)
    bnez    $k0,.Labort
     sw     $s7,FSW_IRQ_STEP($s0)
    ori     $k1,$zero,1
    sw      $k1,FSW_ENTRIES($s0)

    mfc0    $k0,$9
    lw      $k1,8($s5)
    sw      $k0,FSW_IRQ_MI_LO($s0)
    mfc0    $k0,$9
    sw      $k1,FSW_IRQ_MI($s0)
    sw      $k0,FSW_IRQ_MI_HI($s0)
    andi    $k1,$k1,FSW_DP
    beqz    $k1,.Labort
     ori    $k1,$zero,0x800
    mfc0    $k0,$9
    sw      $k1,0($s5)
    sync
    mfc0    $k1,$9
    sw      $k0,FSW_ACK_LO($s0)
    sw      $k1,FSW_ACK_HI($s0)
    lw      $k1,8($s5)
    sw      $k1,FSW_ACK_MI($s0)
    ori     $s6,$zero,1
    mfc0    $k0,$9
    sw      $k0,FSW_ERET($s0)
    eret
     nop
.Labort:
    ori     $k0,$zero,3
    sw      $k0,FSW_ERROR($s0)
    lw      $k0,FSW_ABORT_PC($s0)
    mtc0    $k0,$14
    ori     $k0,$s1,2
    mtc0    $k0,$12
    nop
    nop
    nop
    eret
     nop
    .balign 32,0
accu_fsw_handler_end:

accu_fsw_runner:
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
    move    $s0,$a0
    move    $s1,$a1
    lw      $s2,FSW_ARM($s0)
    li      $s3,FSW_DATA
    lui     $s5,0xa430
    move    $s6,$zero
    move    $s7,$zero

    /* Warm the whole leaf, vector and handler after the last stack
       access. Live and input lines use disjoint D-cache indices. */
    li      $t0,VHC_RUNNER
    addiu   $t1,$t0,accu_fsw_runner_end-accu_fsw_runner
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    li      $t0,0x80000180
    cache   0x14,0($t0)
    li      $t0,VHC_HANDLER
    addiu   $t1,$t0,accu_fsw_handler_end-accu_fsw_handler
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    move    $t0,$s0
    addiu   $t1,$s0,FSW_LIVE_BYTES
3:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,3b
     nop
    move    $t0,$s3
    addiu   $t1,$s3,FSW_LINES*16
4:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,4b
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
    xori    $t8,$t8,FSW_ANCHOR-2
    bnez    $t8,.Lnext_beam
     andi   $t8,$t3,0x3fe
    xori    $t8,$t8,FSW_ANCHOR
    beqz    $t8,.Lanchor
     nop
.Lnext_beam:
    subu    $t8,$t4,$t5
    sltu    $t8,$t8,$t6
    move    $t2,$t3
    bnez    $t8,.Lbeam
     move   $t0,$t1
    b       .Lerror
     ori    $t0,$zero,1

.Lanchor:
    sw      $t2,FSW_BEAM_PRE($s0)
    sw      $t3,FSW_BEAM($s0)
    sw      $t0,FSW_ANCHOR_LO($s0)
    sw      $t4,FSW_ANCHOR_HI($s0)
    lw      $t8,FSW_AGE($s0)
    addu    $t8,$t8,$t4
    addiu   $s4,$t4,FSW_WORK_AGE
    lui     $t7,0xa410
    lw      $t1,FSW_END($s0)
.Loffer_wait:
    mfc0    $t0,$9
    subu    $t2,$t0,$t8
    bltz    $t2,.Loffer_wait
     nop
    mfc0    $t0,$9
accu_fsw_offer:
    sw      $t1,4($t7)
    sync
    mfc0    $t1,$9
    sw      $t0,FSW_OFFER_LO($s0)
    sw      $t1,FSW_OFFER_HI($s0)
    bnez    $s2,.Lopen_wait
     nop

    /* The drained arm independently observes MI.DP and ACKs it
       while interrupts are still disabled. */
.Ldrain:
    bal     .Lraw_dp
     nop
    bnez    $t2,.Ldrained
     ori    $t4,$zero,0x800
    subu    $t0,$t1,$s4
    bltz    $t0,.Ldrain
     nop
    b       .Lerror
     ori    $t0,$zero,2
.Ldrained:
    mfc0    $t0,$9
    sw      $t4,0($s5)
    sync
    mfc0    $t1,$9
    lw      $t2,8($s5)
    sw      $t0,FSW_ACK_LO($s0)
    sw      $t1,FSW_ACK_HI($s0)
    sw      $t2,FSW_RAW_AFTER($s0)

.Lopen_wait:
    /* All arms execute the same opening and foreground from here.
       Hold the CPU gate closed in HELD and RAW with EXL left clear. */
    sltiu   $t0,$s2,FSW_HELD
    or      $t0,$t0,$s1
    ori     $t0,$t0,0x400
    move    $a1,$zero
    addiu   $a2,$s0,FSW_PROGRESS
    addiu   $a3,$a2,4*FSW_GROUPS
    xori    $t1,$s2,FSW_RAW
    sltiu   $t3,$t1,1
.Lwork_wait:
    mfc0    $t1,$9
    subu    $t2,$t1,$s4
    bltz    $t2,.Lwork_wait
     nop
    lw      $t2,8($s5)
    mfc0    $t4,$9
    sw      $t1,FSW_OPEN_MI_LO($s0)
    sw      $t2,FSW_OPEN_MI($s0)
    sw      $t4,FSW_OPEN_MI_HI($s0)
    /* Free-running Count is half PClock (VR4300 manual §6.3.3).
       Stamp before enabling IE so an interrupt cannot hide the opening. */
    mfc0    $t1,$9
accu_fsw_work:
    mtc0    $t0,$12
    sw      $t1,FSW_OPEN($s0)
    nop
    nop

.Lgroup:
    ori     $a0,$zero,FSW_ROUNDS
.Lround:
    .set fsw_line,0
    .rept FSW_LINES
    lw      $t4,16*fsw_line($s3)
    addu    $a1,$a1,$t4
    .set fsw_line,fsw_line+1
    .endr
    addiu   $s7,$s7,1
    beqz    $s6,.Lobserve
     addiu  $a0,$a0,-1
    /* First completed foreground round tagged after the real ERET. */
    mfc0    $t4,$9
    sw      $t4,FSW_RESUME($s0)
    sw      $s7,FSW_RESUME_STEP($s0)
    move    $s6,$zero
.Lobserve:
    beqz    $t3,.Lnext_round
     nop
    bal     .Lraw_dp
     nop
    xori    $t3,$t2,FSW_DP
.Lnext_round:
    bnez    $a0,.Lround
     nop
    mfc0    $t4,$9
    sw      $t4,0($a2)
    addiu   $a2,$a2,4
    bne     $a2,$a3,.Lgroup
     nop

accu_fsw_close:
    mfc0    $t0,$9
    mtc0    $s1,$12
    nop
    nop
    nop
    sw      $t0,FSW_CLOSE($s0)
    mfc0    $t0,$9
    lw      $t2,8($s5)
    mfc0    $t1,$9
    mfc0    $t4,$13
    sw      $t0,FSW_CLOSE_MI_LO($s0)
    sw      $t2,FSW_CLOSE_MI($s0)
    sw      $t1,FSW_CLOSE_MI_HI($s0)
    sw      $t4,FSW_CLOSE_CAUSE($s0)
    b       .Lexit
     sw     $a1,FSW_SUM($s0)

    /* Keep the negative and positive apertures separate. For RAW
       this is active only until the first positive observation. */
.Lraw_dp:
    mfc0    $t0,$9
    lw      $t2,8($s5)
    mfc0    $t1,$9
    andi    $t4,$t2,FSW_DP
    bnez    $t4,1f
     nop
    sw      $t0,FSW_RAW_LAST_LO($s0)
    b       2f
     sw     $t1,FSW_RAW_LAST_HI($s0)
1:  sw      $t0,FSW_RAW_FIRST_LO($s0)
    sw      $t1,FSW_RAW_FIRST_HI($s0)
    sw      $t2,FSW_RAW_MI($s0)
2:  jr      $ra
     move   $t2,$t4

.Lerror:
    sw      $t0,FSW_ERROR($s0)
.Lexit:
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
    .globl accu_fsw_abort
accu_fsw_abort = .Lexit

    .balign 32,0
accu_fsw_runner_end:
    .set pop
