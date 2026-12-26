#include "adjacent_replacement_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.adjacent_replacement_image,"a",@progbits
    .balign 32
    .globl adr_image, adr_loop, adr_spacer, adr_end
    .globl adr_sync, adr_late
    .globl adr_warm_limit, adr_anchor_dispatch, adr_epoch, adr_epoch_end, adr_epoch_preload
    .globl adr_epoch_control, adr_admission, adr_admission_end
    .globl adr_admission_log, adr_log

    .macro itags first, lines, dest
    lui     $t0,ADR_CODE >> 16
    ori     $t0,$t0,(ADR_CODE + \first) & 0xffff
    addiu   $t1,$t0,32 * \lines
    addiu   $t2,$a1,\dest
1:  cache   0x04,0($t0)
    addiu   $t0,$t0,32
    addiu   $t2,$t2,4
    mfc0    $t3,$28
    bne     $t0,$t1,1b
     sw     $t3,-4($t2)
    .endm

    .macro dtags dest
    lui     $t0,ADR_DEMAND >> 16
    ori     $t0,$t0,ADR_DEMAND & 0xffff
    addiu   $t1,$a1,\dest
    lw      $t2,ADR_LENGTH($a1)
1:  cache   0x05,0($t0)
    addu    $t0,$t0,$a2
    addiu   $t1,$t1,4
    mfc0    $t3,$28
    addiu   $t2,$t2,-1
    bnez    $t2,1b
     sw     $t3,-4($t1)
    .endm

adr_image:
    sd      $s0,ADR_SAVE($a1)
    sd      $s1,ADR_SAVE+8($a1)
    sd      $s2,ADR_SAVE+16($a1)
    sd      $s3,ADR_SAVE+24($a1)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,ADR_TAG_SAVE($a1)
    sw      $t1,ADR_TAG_SAVE+4($a1)
    lui     $t0,ADR_CODE >> 16
    ori     $t0,$t0,ADR_CODE & 0xffff
adr_warm_limit:
    addiu   $t1,$t0,ADR_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    itags   ADR_PAD,ADR_FIRST_I,ADR_IPRE
    itags   ADR_SPACER,ADR_GAP/8,ADR_IPRE+4*ADR_FIRST_I
    dtags   ADR_DPRE
    lui     $t0,0xa470
    lui     $t1,0xa440
    mfc0    $t4,$9
    lw      $t2,16($t0)
    mfc0    $t5,$9
    lw      $t3,16($t1)
    sw      $t2,ADR_RI($a1)
    sw      $t3,ADR_BEAM($a1)
    sw      $t4,ADR_RI_BEFORE($a1)
    sw      $t5,ADR_RI_BEFORE+4($a1)
    sync
adr_anchor_dispatch:
    b       .Lanchor_gate
     nop

    .org adr_image + ADR_PAD
    .rept 5
    nop
    .endr
    b       .Lopen
     nop

    .org adr_image + ADR_OPEN
.Lopen:
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
    nop
    /* VR4300 §4.6.5: the independent decrement fills the load-delay
       slot. §4.9: a returned load can leave its dirty victim buffered. */
    .org adr_image + ADR_LOOP
adr_loop:
.Lloop:
    lw      $t0,0($a0)
    addiu   $v1,$v1,-1
    bnez    $v1,.Lloop
     addiu  $a0,$a0,16
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
adr_sync:
    sync
    mfc0    $v0,$9
    nop
    nop
.Lsync_second:
    mfc0    $v1,$9
adr_log:
    sw      $t3,ADR_STAMP($a1)
    sw      $t4,ADR_STAMP+4($a1)
.Llog_more:
    sw      $t5,ADR_STAMP+8($a1)
    sw      $t6,ADR_STAMP+12($a1)
    sw      $t7,ADR_STAMP+16($a1)
    sw      $t8,ADR_STAMP+20($a1)
    sw      $v0,ADR_SYNC($a1)
    sw      $v1,ADR_SYNC+4($a1)
    sw      $k0,ADR_TAPS($a1)
    sw      $k1,ADR_TAPS+4($a1)
    sw      $s0,ADR_EDGE($a1)
    sw      $s1,ADR_EDGE+4($a1)
    sw      $s2,ADR_ANCHORED($a1)
    sw      $s3,ADR_PRIMED($a1)
    sw      $t0,ADR_VALUE($a1)
    sw      $a0,ADR_END($a1)
    itags   ADR_PAD,ADR_FIRST_I,ADR_IPOST
    itags   ADR_SPACER,ADR_GAP/8,ADR_IPOST+4*ADR_FIRST_I
    dtags   ADR_DPOST
    lui     $t0,0xa470
    lui     $t1,0xa440
    lw      $t2,16($t0)
    lw      $t3,16($t1)
    sw      $t2,ADR_RI+4($a1)
    sw      $t3,ADR_BEAM+4($a1)
    lw      $t0,ADR_TAG_SAVE($a1)
    lw      $t1,ADR_TAG_SAVE+4($a1)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,ADR_SAVE($a1)
    ld      $s1,ADR_SAVE+8($a1)
    ld      $s2,ADR_SAVE+16($a1)
    ld      $s3,ADR_SAVE+24($a1)
    jr      $ra
     nop

    .org adr_image + ADR_SPACER
adr_spacer:
    .rept ADR_GAP - 2
    nop
    .endr
    b       .Lloop
     nop
.Lanchor_gate:
    lw      $t0,ADR_VI_LAUNCH($a1)
    nop
    bnez    $t0,.Lvi_compare
     nop
    sru_refresh_poll
    move    $s0,$v0
    move    $s1,$t7
    move    $s2,$v1
.Lanchor_ready:
    lui     $t0,ADR_PRIME >> 16
    ori     $t0,$t0,ADR_PRIME & 0xffff
    lw      $s3,0($t0)
    /* The primer output slot holds the cohort origin until close. */
    lw      $t8,ADR_PRIMED($a1)
    lw      $t0,ADR_LAUNCH_AGE($a1)
    mfc0    $t6,$9
1:  subu    $t6,$t6,$s1
    sltu    $t6,$t6,$t0
    bnez    $t6,1b
     mfc0   $t6,$9
    lw      $v1,ADR_LENGTH($a1)
    move    $k0,$zero
    move    $k1,$zero
    lui     $t9,ADR_CODE >> 16
    ori     $t9,$t9,(ADR_CODE + ADR_PAD + 20) & 0xffff
    accu_count_phase_jump $t8
.Lvi_compare:
    /* Start the empty-window VI only after the longest preflight
       (including the instruction fills and tag walk) has finished. */
    lui     $t0,0xa440
    ori     $t1,$zero,2
    sw      $t1,0($t0)
    sync
    lw      $t1,16($t0)
    sw      $t1,ADR_BEAM($a1)
    /* The epoch visitor also uses this Cause-only poll with its own
       compare selection and return path. Keep the original slots. */
    .macro compare_poll ready
    li      $t9,200000
    mfc0    $s0,$9
    mfc0    $t4,$9
.Lvi_poll\@:
    .macro vi_sample
    mfc0    $t1,$13
    mfc0    $t7,$9
    sll     $t1,$t1,21
    addiu   $t9,$t9,-1
    or      $t1,$t1,$t9
    .endm
    vi_sample
    bltz    $t1,.Lvi_ready\@
     mfc0   $t8,$9
    vi_sample
    bltz    $t1,.Lvi_from_t4\@
     mfc0   $s0,$9
    vi_sample
    bgez    $t1,.Lvi_poll\@
     mfc0   $t4,$9
    b       .Lvi_ready\@
     move   $s0,$t8
.Lvi_from_t4\@:
    move    $s0,$t4
.Lvi_ready\@:
    slt     $s2,$t9,$zero
    xori    $s2,$s2,1
    b       \ready
     move   $s1,$t7
    .purgem vi_sample
    .endm
    compare_poll .Lanchor_ready

    .org adr_image + ADR_LATE_PAD
adr_late:
    .rept ADR_GAP
    nop
    .endr
    sync
    mfc0    $v0,$9
    b       .Lsync_second
     nop

    .org adr_image + ADR_BYTES
adr_end:

/* The continuous path is installed only for the new selectors. The
   existing sampler, Count triplets and LW stay at their original PCs. */
adr_epoch:
    lui     $t0,0xa440
    lw      $t1,16($t0)
    nop
    andi    $t2,$t1,0x3fe
    sltiu   $t3,$t2,516
    addiu   $t2,$t2,6
    bnez    $t3,1f
     nop
    ori     $t2,$zero,4
1:  mfc0   $t4,$9
    sw      $t2,12($t0)
    sync
    sw      $zero,16($t0)
    sync
    mfc0    $t5,$9
    sw      $t1,ADR_ARM_BEAM($a1)
    sw      $t2,ADR_COMPARE($a1)
    sw      $t4,ADR_ARM_COUNT($a1)
    sw      $t5,ADR_ARM_COUNT+4($a1)
    /* MI acknowledgment can precede CPU Cause deassertion. Establish a
       low sample before admitting the next positive compare. */
    ori     $t6,$zero,128
1:  mfc0    $t1,$13
    mfc0    $t4,$9
    sll     $t7,$t1,21
    bgez    $t7,2f
     addiu  $t6,$t6,-1
    bnez    $t6,1b
     nop
2:  sw      $t1,ADR_ARM_CAUSE($a1)
    sw      $t4,ADR_ARM_CAUSE+4($a1)
    compare_poll .Lepoch_ready
.Lepoch_ready:
adr_epoch_control:
    lui     $t0,ADR_PRIME >> 16
    ori     $t0,$t0,ADR_PRIME & 0xffff
.Lepoch_prime:
    lw      $s3,0($t0)
    lw      $v1,ADR_LENGTH($a1)
    lw      $t0,ADR_LAUNCH_AGE($a1)
    lw      $t1,ADR_MARKER($a1)
    sll     $t8,$s1,1
    addiu   $t8,$t8,2 * ADR_EPOCH_LEAD
    addu    $t8,$t8,$t0
    beqz    $t1,.Lepoch_gate
     nop
    /* A separate marker visitor samples old BANK far enough ahead of
       the slot for the register transaction to settle. Dirty walks
       never execute this access. */
    addiu   $t0,$s1,2700
1:  mfc0    $t4,$9
    nop
    subu    $t7,$t4,$t0
    bltz    $t7,1b
     nop
adr_epoch_preload:
    lw      $t1,0($a0)
    mfc0    $t5,$9
    sw      $t4,ADR_MARKER_PRE($a1)
    sw      $t1,ADR_MARKER_PRE+4($a1)
    sw      $t5,ADR_MARKER_PRE+8($a1)
.Lepoch_gate:
    srl     $t0,$t8,1
    addiu   $t0,$t0,-32
    move    $k0,$zero
    move    $k1,$zero
    /* Compare modulo the low 31 Count bits, like the doubled target. */
1:  mfc0   $t6,$9
    nop
    subu    $t6,$t6,$t0
    sll     $t6,$t6,1
    bltz    $t6,1b
     nop
    /* This Count pair is three CPU clocks apart. Jump into cached NOPs
       so the opening's third MFC0 is exactly at the doubled target.
       The fixed second-MFC0-to-third-MFC0 path is 27 CPU clocks. */
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    subu    $t6,$t7,$t6
    ori     $t3,$zero,2
    subu    $t6,$t3,$t6
    sll     $t7,$t7,1
    addu    $t7,$t7,$t6
    subu    $t7,$t8,$t7
    addiu   $t7,$t7,-27
    sltiu   $t3,$t7,129
    beqz    $t3,.Lepoch_missed
     sll    $t7,$t7,2
    lui     $t9,ADR_CODE >> 16
    ori     $t9,$t9,(ADR_CODE + (.Lepoch_ladder_end - adr_image)) & 0xffff
    subu    $t9,$t9,$t7
    jr      $t9
     nop
    .rept 128
    nop
    .endr
.Lepoch_ladder_end:
    b       .Lopen
     nop
.Lepoch_missed:
    b       .Lopen
     move   $s2,$zero

    .org adr_image + ADR_EPOCH_BYTES
adr_epoch_end:
adr_admission:
    /* Matched control writes on the same Count/VI compare. Only the
       control data changes. This runs well ahead of the timed opening. */
    lw      $t1,ADR_ADMISSION_MODE($a1)
    lui     $t0,0xa440
    mfc0    $t2,$9
    sw      $t1,0($t0)
    sync
    mfc0    $t3,$9
    sw      $t2,ADR_CONTROL_EDGE($a1)
    sw      $t3,ADR_CONTROL_EDGE+4($a1)
    lw      $t1,ADR_ADMISSION_MASK($a1)
    lui     $t0,0xa470
    beqz    $t1,1f
     nop
    /* RI STATUS is a separate mask companion. The blind refill and
       isolated load never issue this pre-terminal RI access. */
    mfc0    $t2,$9
    lw      $t1,28($t0)
    mfc0    $t3,$9
    sw      $t2,ADR_MASK_BEFORE($a1)
    sw      $t1,ADR_MASK_BEFORE+4($a1)
    sw      $t3,ADR_MASK_BEFORE+8($a1)
1:  lui     $t0,ADR_PRIME >> 16
    b       .Lepoch_prime
     ori    $t0,$t0,ADR_PRIME & 0xffff

adr_admission_log:
    /* The second SYNC Count sample has completed. Witness the dirty
       mask before timestamp or tag logging can change it. */
    lui     $t9,0xa470
    mfc0    $t1,$9
    lw      $a3,28($t9)
    mfc0    $t2,$9
    sw      $t1,ADR_MASK_AFTER($a1)
    sw      $a3,ADR_MASK_AFTER+4($a1)
    sw      $t2,ADR_MASK_AFTER+8($a1)
    sw      $t3,ADR_STAMP($a1)
    b       .Llog_more
     sw     $t4,ADR_STAMP+4($a1)

    .org adr_image + ADR_ADMISSION_BYTES
adr_admission_end:
    .set pop
