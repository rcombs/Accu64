#include "interleaved_dirty_walk_layout.h"
#include "cpu/count_phase_gate.inc"
#ifdef IPD_HISTORY_PHASE
#include "rdram/sru_refresh_poll.inc"
#endif

    .set push
    .set noreorder
    .set noat
#ifdef IPD_HISTORY_ORIGIN
    .section .rodata.first_dirty_pair_origin_image,"a",@progbits
    .globl fdh_finish
#elif defined(IPD_HISTORY)
    .section .rodata.first_dirty_pair_history_image,"a",@progbits
    .globl fdh_finish
#elif defined(IPD_EXTRA_SLOT)
    .section .rodata.dirty_walk_recurrence_image,"a",@progbits
#elif defined(IPD_LINE_CROSSING)
    .section .rodata.dirty_walk_line_image,"a",@progbits
#else
    .section .rodata.interleaved_dirty_walk_image,"a",@progbits
#endif
    .balign 32
    .globl ipd_image,ipd_body,ipd_close,ipd_end

    .macro tag addr,offset
    cache   0x05,0(\addr)
    nop
    mfc0    $t6,$28
    sw      $t6,\offset($s0)
    .endm

    .macro walk_tags offset
    li      $t1,IPD_WALK0
    li      $t2,IPD_WALK1
    addiu   $t0,$s0,\offset
    lw      $t9,IPD_ITER($s0)
1:  cache   0x05,0($t1)
    nop
    mfc0    $t6,$28
    cache   0x05,0($t2)
    nop
    mfc0    $t7,$28
    sw      $t6,0($t0)
    sw      $t7,IPD_LINES*4($t0)
    addiu   $t1,$t1,16
    addiu   $t2,$t2,16
    addiu   $t9,$t9,-1
    bnez    $t9,1b
     addiu  $t0,$t0,4
    .endm

    .macro prepare_pair
#ifdef IPD_HISTORY_PHASE
    li      $t9,IPD_CODE
    addiu   $t9,$t9,.Lfdh_condition-ipd_image
    jalr    $a2,$t9
     nop
#endif
#ifdef IPD_HISTORY
    mfc0    $t3,$9
    sw      $t3,FDH_PREP($s0)
#endif
    lw      $t3,0($s1)
    lw      $t4,0($s2)
    sw      $t3,IPD_SEED($s0)
    sw      $t4,IPD_SEED+4($s0)
    li      $t2,XDS_B_MARK
    sw      $t2,0($s2)
#ifdef IPD_HISTORY
    mfc0    $t3,$9
    sw      $t3,FDH_PREP+4($s0)
#endif
    tag $s1,IPD_PRETAG
    tag $s2,IPD_PRETAG+4
    tag $s3,IPD_PRETAG+8
    tag $fp,IPD_PRETAG+12
    walk_tags IPD_WALK_PRE
    .endm

ipd_image:
    addiu   $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $fp,64($sp)
    sd      $gp,72($sp)
    move    $s0,$a0
    li      $s1,IPD_A
    lw      $s2,IPD_B_ADDR($s0)
    li      $s3,IPD_SPILL
    li      $s4,IPD_WALK0
    li      $s5,IPD_WALK1
    lw      $s6,IPD_ITER($s0)
    lw      $s7,IPD_ORIGIN($s0)
    li      $fp,IPD_HIT
    li      $gp,XDS_HIT_WORD
    mfc0    $t3,$28
    mfc0    $t4,$29
    sw      $t3,IPD_TAG_SAVE($s0)
    sw      $t4,IPD_TAG_SAVE+4($s0)

    li      $t0,IPD_CODE
    addiu   $t1,$t0,ipd_end-ipd_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    move    $t1,$s4
    move    $t2,$s5
    move    $t9,$s6
    lw      $t3,IPD_COLD($s0)
1:  cache   0x01,0($t1)
    cache   0x01,0($t2)
    bnez    $t3,2f
     nop
    lw      $t6,0($t1)
    lw      $t7,4($t2)
2:  addiu   $t1,$t1,16
    addiu   $t2,$t2,16
    addiu   $t9,$t9,-1
    bnez    $t9,1b
     nop

    /* Warm all trace and witness lines before the beam anchor. The A
       then B read leaves the intended tag at the replacement index. */
    move    $t0,$s0
#ifdef IPD_HISTORY_ORIGIN
    addiu   $t1,$s0,(FDO_BYTES+15)&-16
#elif defined(IPD_HISTORY_PHASE)
    addiu   $t1,$s0,(FDH_LIVE_BYTES+15)&-16
#elif defined(IPD_HISTORY)
    addiu   $t1,$s0,(FDH_BYTES+15)&-16
#elif defined(IPD_LINE_CROSSING)
    addiu   $t1,$s0,(DLC_BYTES+15)&-16
#else
    addiu   $t1,$s0,(IPD_BYTES+15)&-16
#endif
1:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,1b
     nop
    lw      $t0,0($fp)
    lw      $t0,0($s3)
#ifdef IPD_HISTORY
    /* Hit invalidation of the fixture lines leaves unrelated dirty
       tags at these indices. Drain those before the A/B preparation,
       then establish both backing pages without populating D-cache. */
    cache   0x01,0($s1)
    cache   0x01,0($s2)
    sync
    lui     $t0,0x2000
    or      $t1,$s1,$t0
    or      $t2,$s2,$t0
    lw      $t3,0($t1)
    lw      $t4,0($t2)
    sync
#endif
#ifdef IPD_HISTORY_ORIGIN
    /* Align preparation before loading A/B. No cache maintenance or
       result publication runs between preparation and the first pair. */
    lui     $t0,0xa440
    lw      $v1,FDO_ANCHOR($s0)
    addiu   $v1,$v1,-2
    mfc0    $t3,$9
    lw      $t2,16($t0)
    andi    $t2,$t2,0x3fe
    li      $t4,XDS_EDGE_LIMIT
    addu    $t4,$t4,$t3
.Lfdo_prep_edge:
    mfc0    $t7,$9
    lw      $t5,16($t0)
    mfc0    $t6,$9
    andi    $t5,$t5,0x3fe
    subu    $t8,$t6,$t4
    bgez    $t8,.Ltimeout
     addiu  $t1,$t2,2
    bne     $t5,$v1,.Lfdo_prep_next
     nop
    beq     $t5,$t1,.Lfdo_prep_found
     nop
.Lfdo_prep_next:
    move    $t2,$t5
    b       .Lfdo_prep_edge
     move   $t3,$t7
.Lfdo_prep_found:
    sw      $t3,FDO_PREP_EDGE($s0)
    sw      $t6,FDO_PREP_EDGE+4($s0)
#elif defined(IPD_HISTORY)
    lw      $t3,FDH_FRESH($s0)
    bnez    $t3,.Lbefore_edge
     nop
#endif
    prepare_pair
.Lbefore_edge:
#ifdef IPD_HISTORY_PHASE
    b       .Lcompare_edge
     nop
#elif defined(IPD_LINE_CROSSING)
    lw      $t0,DLC_COMPARE($s0)
    bnez    $t0,.Lcompare_edge
     nop
#endif

#ifndef IPD_HISTORY_PHASE
    lui     $t0,0xa440
    mfc0    $t3,$9
    lw      $t2,16($t0)
    andi    $t2,$t2,0x3fe
    li      $t4,XDS_EDGE_LIMIT
    addu    $t4,$t4,$t3
#if defined(IPD_HISTORY_ORIGIN)
    lw      $v1,FDO_ANCHOR($s0)
#elif defined(IPD_LINE_CROSSING)
    lw      $v1,DLC_ANCHOR($s0)
#endif
.Ledge:
    mfc0    $t7,$9
    lw      $t5,16($t0)
    mfc0    $t6,$9
    andi    $t5,$t5,0x3fe
    subu    $t8,$t6,$t4
    bgez    $t8,.Ltimeout
     addiu  $t1,$t2,2
#if defined(IPD_HISTORY_ORIGIN) || defined(IPD_LINE_CROSSING)
    bne     $t5,$v1,.Lnext_edge
     nop
#endif
    beq     $t5,$t1,.Lfound
     nop
.Lnext_edge:
    move    $t2,$t5
    b       .Ledge
     move   $t3,$t7
#endif
.Ltimeout:
    b       .Lleave
     ori    $v0,$zero,1
#if defined(IPD_LINE_CROSSING) || defined(IPD_HISTORY_PHASE)
.Lcompare_edge:
    /* A VI_CURRENT load can complete at different points on the line.
       Observe the already armed compare in Cause and read CURRENT only
       after the time bracket is closed. */
    lui     $t0,0xa440
#ifdef IPD_HISTORY_PHASE
    lw      $v1,FDH_ANCHOR($s0)
#else
    lw      $v1,DLC_ANCHOR($s0)
#endif
    li      $t4,XDS_EDGE_LIMIT
    mfc0    $t3,$9
    addu    $t4,$t4,$t3
1:  mfc0    $t5,$13
    mfc0    $t6,$9
    andi    $t5,$t5,0x400
    bnez    $t5,2f
     subu   $t8,$t6,$t4
    bltz    $t8,1b
     move   $t3,$t6
    b       .Ltimeout
     nop
2:  lw      $t5,16($t0)
    andi    $t5,$t5,0x3fe
    bne     $t5,$v1,.Ltimeout
     addiu  $t2,$t5,-2
#endif
.Lfound:
    sw      $t3,IPD_EDGE($s0)
    sw      $t6,IPD_EDGE+4($s0)
    sw      $t2,IPD_BEAM($s0)
    sw      $t5,IPD_BEAM+4($s0)
#ifdef IPD_HISTORY
    lw      $t3,FDH_FRESH($s0)
    beqz    $t3,.Lafter_prepare
     nop
    prepare_pair
.Lafter_prepare:
    lw      $t6,IPD_EDGE+4($s0)
#endif
#ifdef IPD_HISTORY_PHASE
    addiu   $t8,$t6,FDH_OPEN_AGE-10
#endif
#ifdef IPD_LINE_CROSSING
    lw      $t4,DLC_AGE($s0)
    addu    $t6,$t6,$t4
#else
    addiu   $t6,$t6,IPD_EDGE_AGE
#endif
1:  mfc0    $t4,$9
    subu    $t4,$t4,$t6
    bltz    $t4,1b
     nop
#ifdef IPD_HISTORY
    lw      $t1,FDH_PRIMER_ADDR($s0)
    mfc0    $t3,$9
    lw      $t0,0($t1)
    mfc0    $t4,$9
    sw      $t3,FDH_READ($s0)
    sw      $t4,FDH_READ+4($s0)
#else
    li      $t1,IPD_PRIME|0x20000000
    lw      $t0,0($t1)
#endif
    sw      $t0,IPD_PRIMER($s0)
    move    $t0,$zero
    li      $t1,XDS_A_MARK
    li      $t2,XDS_B_MARK
    lw      $a3,IPD_PHASE($s0)
    li      $t9,IPD_CODE
    addiu   $t9,$t9,.Lrunway-ipd_image+20
    accu_count_phase_jump $s7
.Lrunway:
    .rept 5
    nop
    .endr
#ifdef IPD_HISTORY_PHASE
    b       .Lfdh_wait
     nop
.Lfdh_wait:
    /* Wait in six-clock steps after selecting the launch phase. The
       final opening tap is exactly 20 CPU clocks after the last poll. */
    mfc0    $t5,$9
    nop
    nop
    subu    $t6,$t5,$t8
    bltz    $t6,.Lfdh_wait
     nop
    .rept 4
    nop
    .endr
#endif
    b       .Lopen
     nop

    .org ipd_image+IPD_BODY-36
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
ipd_body:
    .rept IPD_PERIOD-3
    nop                         /* Patched straight-line schedule. */
    .endr
#ifdef IPD_EXTRA_SLOT
    nop                         /* Same access PCs and one later backedge. */
#endif
    addiu   $s6,$s6,-1
    bnez    $s6,ipd_body
     nop
ipd_close:
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
#ifdef IPD_HISTORY
fdh_finish:
#endif
    sw      $t3,IPD_STAMPS($s0)
    sw      $t4,IPD_STAMPS+4($s0)
    sw      $t5,IPD_STAMPS+8($s0)
    sw      $t6,IPD_STAMPS+12($s0)
    sw      $t7,IPD_STAMPS+16($s0)
    sw      $t8,IPD_STAMPS+20($s0)
    sw      $v0,IPD_VALUES($s0)
    sw      $v1,IPD_VALUES+4($s0)
    sw      $a0,IPD_VALUES+8($s0)
    sw      $a2,IPD_VALUES+12($s0)
    sw      $a1,IPD_VALUES+16($s0)
    sw      $a3,IPD_VALUES+20($s0)
    sw      $t2,IPD_VALUES+24($s0)
    sw      $t0,IPD_ERRORS($s0)
    sync
    mfc0    $t3,$9
    sw      $t3,IPD_ORDER($s0)
#ifdef IPD_LINE_CROSSING
    /* The measured body and SYNC are complete before this VI read. */
    lui     $t4,0xa440
    mfc0    $t5,$9
    lw      $t6,16($t4)
    mfc0    $t7,$9
    sw      $t5,DLC_AFTER($s0)
    sw      $t6,DLC_AFTER+4($s0)
    sw      $t7,DLC_AFTER+8($s0)
#endif
    tag $s1,IPD_POSTTAG
    tag $s2,IPD_POSTTAG+4
    tag $s3,IPD_POSTTAG+8
    tag $fp,IPD_POSTTAG+12
    walk_tags IPD_WALK_POST
    lui     $t4,0x2000
    or      $t5,$s1,$t4
    or      $t6,$s2,$t4
    lw      $t0,0($t5)
    lw      $t1,0($t6)
    sw      $t0,IPD_BACKING($s0)
    sw      $t1,IPD_BACKING+4($s0)
    cache   0x15,0($s1)
    cache   0x15,0($s2)
    cache   0x15,0($s3)
    sync
#ifdef IPD_HISTORY_PHASE
    /* The measured body and its cache witnesses are complete.
       Take an independent rising BANK bracket with refresh enabled. */
    lui     $t4,0xa470
    lw      $t5,16($t4)
    sw      $t5,FDH_RI_CLOSE($s0)
    sru_refresh_poll
    sw      $v0,FDH_BANK($s0)
    sw      $t7,FDH_BANK+4($s0)
    bnez    $v1,.Lleave
     move   $v0,$zero
    b       .Lleave
     ori    $v0,$zero,2
#endif
    move    $v0,$zero
.Lleave:
    lw      $t3,IPD_TAG_SAVE($s0)
    lw      $t4,IPD_TAG_SAVE+4($s0)
    mtc0    $t3,$28
    mtc0    $t4,$29
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $fp,64($sp)
    ld      $gp,72($sp)
    jr      $ra
     addiu  $sp,$sp,80
#ifdef IPD_HISTORY_PHASE
    /* Use the same guarded origin for the independent preparation
       gate. The link in a2 keeps the worker's return in ra intact.
       Each of the two preparation sites returns through this path. */
.Lfdh_condition:
    lw      $a3,FDH_IN_PHASE($s0)
    li      $t9,IPD_CODE
    addiu   $t9,$t9,.Lfdh_runway-ipd_image+20
    accu_count_phase_jump $s7
.Lfdh_runway:
    .rept 5
    nop
    .endr
    b       .Lfdh_stamp
     nop
.Lfdh_stamp:
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
    sw      $t3,FDH_IN_STAMPS($s0)
    sw      $t4,FDH_IN_STAMPS+4($s0)
    jr      $a2
     sw     $t5,FDH_IN_STAMPS+8($s0)
#endif
    .balign 32
ipd_end:

#if !defined(IPD_HISTORY) && !defined(IPD_EXTRA_SLOT) && !defined(IPD_LINE_CROSSING)
    /* The overlay sorter places this marker after the measured code
       and its C caller. The guest checks the low-memory pages against it. */
    .section .rodata.accu64.after_scopes.final.999.ipd_limit,"a",@progbits
    .globl ipd_overlay_limit
ipd_overlay_limit:
    .word 0
#endif
    .set pop
