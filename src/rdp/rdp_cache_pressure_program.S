#include "rdp_cache_pressure_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.83.rdp_cache_pressure_image,"a",@progbits
    .balign 32
    .globl accu_cache_pressure_image, accu_cache_pressure_store
accu_cache_pressure_image:
    addiu   $sp,$sp,-96
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    sd      $fp,72($sp)
    sd      $gp,80($sp)
    or      $s0,$a0,$zero
    bgezal  $zero,1f
     nop
1:  addiu   $t0,$ra,.Lhot-1b
    addiu   $t1,$ra,.Lhot_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    sltu    $t2,$t0,$t1
    bnez    $t2,2b
     nop

    .macro count reg
    mfc0    \reg,$9
    .endm

    .macro gate when
1:  count   $t0
    subu    $t1,$t0,\when
    bltz    $t1,1b
     nop
    .endm

    .macro tag op,addr,dest
    cache   \op,0(\addr)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,\dest($s0)
    .endm

    .balign 32
.Lhot:
    lui     $s1,0xa410
    lui     $s2,0xa440
    lui     $s3,0xa430
    lw      $s4,P_I0($s0)
    lw      $s5,P_I1($s0)
    lw      $s6,P_D0($s0)
    lw      $s7,P_D1($s0)
    lw      $fp,P_SINK($s0)
    lw      $gp,P_STEP($s0)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,P_CP0_TAGLO($s0)
    sw      $t1,P_CP0_TAGHI($s0)
    /* Prime the live lines, then the disjoint sink and opposite tags.
       The first timed demand goes to the primary address. */
    move    $t0,$s0
    addiu   $t1,$s0,PRESS_LIVE_BYTES
1:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    sltu    $t3,$t0,$t1
    bnez    $t3,1b
     nop
    jalr    $s5
     or     $v0,$zero,$zero
    lw      $t0,0($fp)
    lw      $t0,0($s7)
    lw      $t1,P_DIRTY($s0)
    beqz    $t1,1f
     nop
    sw      $zero,4($s7)
1:  tag 0x04,$s5,P_PRE_I_TAG
    tag 0x05,$s7,P_PRE_D_TAG

    count   $a1
    lw      $t2,16($s2)
    move    $t9,$a1
    ori     $t6,$zero,PRESS_BEAM-2
    ori     $t7,$zero,PRESS_BEAM
    li      $t8,PRESS_LIMIT
.Lline:
    count   $t0
    lw      $t3,16($s2)
    count   $t1
    andi    $t4,$t2,0x3fe
    xor     $t4,$t4,$t6
    andi    $t5,$t3,0x3fe
    xor     $t5,$t5,$t7
    or      $t4,$t4,$t5
    beqz    $t4,.Lbeam
     subu   $t4,$t1,$a1
    sltu    $t4,$t4,$t8
    beqz    $t4,.Lreturn
     move   $t2,$t3
    b       .Lline
     move   $t9,$t0
.Lbeam:
    sw      $t2,P_PREV_BEAM($s0)
    sw      $t3,P_BEAM($s0)
    sw      $t9,P_EDGE_LO($s0)
    sw      $t1,P_EDGE_HI($s0)
    addiu   $a1,$t1,PRESS_LAUNCH
    lw      $t2,P_FROM($s0)
    lw      $t3,P_END($s0)
    sw      $t2,0($s1)
    sync
    gate    $a1
    count   $t0
    sw      $t3,4($s1)
    sync
    count   $t1
    sw      $t0,P_OFFER_LO($s0)
    sw      $t1,P_OFFER_HI($s0)
    addiu   $a2,$t1,PRESS_BLOCK
    addiu   $a1,$t1,PRESS_PAD
    or      $a3,$zero,$zero
    or      $v0,$zero,$zero
    or      $v1,$zero,$zero
    lw      $a0,P_SLOTS($s0)
    b       .Lslot
     nop

    .balign 32
.Lslot:
    gate    $a1
    /* Stop adding work ahead of the fixed observation aperture. If
       accesses overrun their nominal slots, retain the completed work. */
    addiu   $t1,$a2,-PRESS_OBSERVER_GUARD
    subu    $t1,$t0,$t1
    bgez    $t1,.Lskip_slots
     nop
    count   $t6
    jalr    $s4
     nop
    lw      $t0,0($s6)
accu_cache_pressure_store:
    sw      $v0,4($fp)                 /* Dirty replaces fp with the demand base. */
    count   $t7
    li      $t1,PRESS_DATA
    xor     $t0,$t0,$t1
    or      $v1,$v1,$t0

    subu    $t0,$t6,$a1
    lw      $t1,P_MAX_OPEN($s0)
    sltu    $t2,$t1,$t0
    beqz    $t2,1f
     nop
    sw      $t0,P_MAX_OPEN($s0)
1:  sltiu   $t2,$t0,9
    lw      $t1,P_LATE($s0)
    xori    $t2,$t2,1
    addu    $t1,$t1,$t2
    sw      $t1,P_LATE($s0)
    subu    $t0,$t7,$t6
    lw      $t1,P_MAX_SPAN($s0)
    sltu    $t2,$t1,$t0
    beqz    $t2,2f
     nop
    sw      $t0,P_MAX_SPAN($s0)
2:  addiu   $t0,$v0,-1
    bnez    $t0,3f
     nop
    sw      $t6,P_FIRST($s0)
    sw      $t7,P_FIRST+4($s0)
3:  sw      $t6,P_LAST($s0)
    sw      $t7,P_LAST+4($s0)
    or      $t0,$s4,$zero
    or      $s4,$s5,$zero
    or      $s5,$t0,$zero
    or      $t0,$s6,$zero
    or      $s6,$s7,$zero
    or      $s7,$t0,$zero
    addiu   $a0,$a0,-1
    bnez    $a0,.Lslot
     addu   $a1,$a1,$gp

    b       .Lsample
     nop
.Lskip_slots:
    lw      $t0,P_SKIPPED($s0)
    addu    $t0,$t0,$a0
    sw      $t0,P_SKIPPED($s0)
.Lsample:
    /* CURRENT and raw MI each have their own bracket. Read the other
       registers only for a retained cut or a newly seen endpoint. */
    gate    $a2
    count   $t0
    lw      $t1,8($s1)
    count   $t2
    count   $t3
    lw      $t4,8($s3)
    count   $t5
    addiu   $a3,$a3,1

    .macro frontier target, observed
    lw      $t7,\observed+4($s0)
    bnez    $t7,9f
     lw     $t8,\target($s0)
    sltu    $t8,$t1,$t8
    bnez    $t8,1f
     nop
    sw      $t2,\observed+4($s0)
    b       9f
     nop
1:  sw      $t0,\observed($s0)
9:
    .endm
    frontier P_EARLY_TARGET,P_EARLY
    frontier P_MID_TARGET,P_MID

    /* t9 / a0 mark first terminal CURRENT and first positive MI. */
    lw      $t7,P_TERMINAL+PS_CUR_HI($s0)
    lw      $t8,P_END($s0)
    or      $t9,$zero,$zero
    bnez    $t7,1f
     nop
    beq     $t1,$t8,2f
     nop
    sw      $t0,P_TERMINAL_LO($s0)
1:  b       3f
     nop
2:  ori     $t9,$zero,1
3:
    lw      $t7,P_IRQ+PS_MI_HI($s0)
    andi    $t8,$t4,0x20
    or      $a0,$zero,$zero
    bnez    $t7,2f
     nop
    bnez    $t8,2f
     sltu   $a0,$zero,$t8
    sw      $t3,P_IRQ_LO($s0)
2:
    addiu   $t7,$a3,-1
    and     $t7,$t7,$a3
    beqz    $t7,.Lobserve
     or     $t6,$t9,$a0
    beqz    $t6,.Ladvance
     nop
.Lobserve:
    lw      $t6,16($s2)
    lw      $t7,12($s1)
    lw      $t8,4($s1)
    count   $a1

    .macro save base,off
    sw      $t0,\off+PS_CUR_LO(\base)
    sw      $t1,\off+PS_CURRENT(\base)
    sw      $t2,\off+PS_CUR_HI(\base)
    sw      $t3,\off+PS_MI_LO(\base)
    sw      $t4,\off+PS_MI(\base)
    sw      $t5,\off+PS_MI_HI(\base)
    sw      $t6,\off+PS_BEAM(\base)
    sw      $t7,\off+PS_STATUS(\base)
    sw      $t8,\off+PS_END(\base)
    sw      $a1,\off+PS_CLOSE(\base)
    sw      $a2,\off+PS_GATE(\base)
    .endm
    /* Preserve the sampled CURRENT opening while computing a cut index. */
    sw      $t0,P_RESERVED1($s0)
    /* Record the same complete state for whichever endpoint opened. */
    beqz    $t9,1f
     nop
    save $s0,P_TERMINAL
1:  beqz    $a0,2f
     nop
    save $s0,P_IRQ
2:  addiu   $t9,$a3,-1
    and     $t9,$t9,$a3
    bnez    $t9,.Ladvance
     nop
    lw      $t9,P_CUT_COUNT($s0)
    sltiu   $t9,$t9,PRESS_CAPTURES
    beqz    $t9,.Ladvance
     nop
    lw      $a0,P_CUT_COUNT($s0)
    sll     $t9,$a0,5
    addu    $t9,$t9,$s0
    sll     $t0,$a0,3
    addu    $t9,$t9,$t0
    sll     $t0,$a0,2
    addu    $t9,$t9,$t0
    /* Preserve the exact sampled values while using t9 as the cut pointer. */
    addiu   $a0,$a0,1
    sw      $a0,P_CUT_COUNT($s0)
    /* Restore the opening from its disjoint cached sample line. */
    lw      $t0,P_RESERVED1($s0)
    addiu   $a0,$t9,P_CUTS
    save $a0,0

.Ladvance:
    sltiu   $t0,$a3,PRESS_MIN_BLOCKS
    bnez    $t0,1f
     nop
    lw      $t1,P_TERMINAL+PS_CUR_HI($s0)
    lw      $t2,P_IRQ+PS_MI_HI($s0)
    beqz    $t1,1f
     nop
    bnez    $t2,.Lfinish
     nop
1:  lw      $t0,P_OFFER_HI($s0)
    subu    $t1,$a2,$t0
    li      $t2,PRESS_LIMIT
    sltu    $t1,$t1,$t2
    beqz    $t1,.Lfinish
     nop
    addiu   $a1,$a2,PRESS_PAD
    addiu   $a2,$a2,PRESS_BLOCK
    b       .Lslot
     lw     $a0,P_SLOTS($s0)

.Lfinish:
    count   $t0
    lw      $t1,8($s1)
    count   $t2
    count   $t3
    lw      $t4,8($s3)
    count   $t5
    lw      $t6,16($s2)
    lw      $t7,12($s1)
    lw      $t8,4($s1)
    count   $a1
    save $s0,P_FINAL
    sw      $v0,P_WORK($s0)
    sw      $a3,P_BLOCKS($s0)
    sw      $v1,P_DATA_OR($s0)
    sw      $s5,P_LAST_I_ADDR($s0)
    sw      $s7,P_LAST_D_ADDR($s0)
    tag 0x04,$s5,P_POST_I_TAG
    tag 0x05,$s7,P_POST_D_TAG
    lw      $t2,P_D0($s0)
    lw      $t3,P_D1($s0)
    lui     $t0,0x2000
    or      $t2,$t2,$t0
    or      $t3,$t3,$t0
    lw      $t0,4($t2)
    lw      $t1,4($t3)
    sw      $t0,P_BACKING_BEFORE($s0)
    sw      $t1,P_BACKING_BEFORE+4($s0)
    cache   0x15,0($s7)
    sync
    lw      $t0,4($t2)
    lw      $t1,4($t3)
    sw      $t0,P_BACKING_AFTER($s0)
    sw      $t1,P_BACKING_AFTER+4($s0)
    lw      $t0,P_CP0_TAGLO($s0)
    lw      $t1,P_CP0_TAGHI($s0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    nop
    nop
.Lreturn:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    ld      $fp,72($sp)
    ld      $gp,80($sp)
    jr      $ra
     addiu  $sp,$sp,96
    .balign 32
.Lhot_end:
    .space PRESS_CODE_BYTES-(.-accu_cache_pressure_image)
    .size accu_cache_pressure_image,.-accu_cache_pressure_image

    .balign 32
    .globl accu_cache_pressure_target
accu_cache_pressure_target:
    addiu   $v0,$v0,1
    jr      $ra
     nop
    .space 32-(.-accu_cache_pressure_target)
    .size accu_cache_pressure_target,.-accu_cache_pressure_target

    .globl accu_cache_pressure_dirty_store
accu_cache_pressure_dirty_store:
    sw      $v0,4($s6)
    .set pop
