#include "rdp_cache_pressure_layout.h"
#include "rdp_dense_fill_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.88.rdp_dense_fill_image,"a",@progbits
    .balign 32
    .globl accu_rdp_dense_fill_image, accu_rdp_dense_fill_store
accu_rdp_dense_fill_image:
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
    lw      $s4,DF_I0($s0)
    lw      $s5,DF_I1($s0)
    lw      $s6,DF_D0($s0)
    lw      $s7,DF_D1($s0)
    lw      $fp,DF_SINK($s0)
    lw      $gp,DF_STEP($s0)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,DF_TAG_SAVE($s0)
    sw      $t1,DF_TAG_SAVE+4($s0)
    /* Prime the live lines, then the disjoint sink and opposite tags.
       The first timed demand goes to the primary address. */
    move    $t0,$s0
    addiu   $t1,$s0,DF_LIVE_BYTES
1:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    sltu    $t3,$t0,$t1
    bnez    $t3,1b
     nop
    jalr    $s5
     or     $v0,$zero,$zero
    lw      $t0,0($fp)
    lw      $t0,0($s7)
    lw      $t1,DF_DIRTY($s0)
    beqz    $t1,1f
     nop
    sw      $zero,4($s7)
1:  tag 0x04,$s5,DF_TAG_PRE
    tag 0x05,$s7,DF_TAG_PRE+4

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
    sw      $t2,DF_EDGE($s0)
    sw      $t3,DF_EDGE+4($s0)
    sw      $t9,DF_EDGE+8($s0)
    sw      $t1,DF_EDGE+12($s0)
    addiu   $a1,$t1,PRESS_LAUNCH
    sw      $a1,DF_START_GATE($s0)
    lw      $t2,DF_FROM($s0)
    lw      $t3,DF_END($s0)
    sw      $t2,0($s1)
    sync
    gate    $a1
    count   $t0
    sw      $t3,4($s1)
    sync
    count   $t1
    sw      $t0,DF_OFFER($s0)
    sw      $t1,DF_OFFER+4($s0)
    addiu   $a1,$t1,PRESS_PAD
    sw      $a1,DF_FIRST_GATE($s0)
#ifdef DENSE_FIXED_TRAIN
    lw      $a2,DF_RESERVED($s0)
#else
    addiu   $a0,$s0,DF_TRACE
    addiu   $a2,$a0,DF_SLOTS*8
#endif
    or      $a3,$zero,$zero         /* Sum of access brackets. */
    or      $v0,$zero,$zero         /* Stub increments exactly once per demand. */
    or      $v1,$zero,$zero         /* OR of data mismatches. */
    or      $t2,$zero,$zero         /* Longest access. */
    or      $t3,$zero,$zero         /* Largest opening delay. */
    or      $t4,$zero,$zero         /* Number of opens at least one slot late. */
    addiu   $t8,$zero,-1            /* First slot that missed a full period. */
    addiu   $t9,$zero,-1            /* Last such slot. */
    li      $t5,PRESS_DATA
    b       .Lslot
     nop

    .balign 32
.Lslot:
    gate    $a1
    count   $t6
    jalr    $s4
     nop
    lw      $t0,0($s6)
accu_rdp_dense_fill_store:
    sw      $v0,4($fp)
    count   $t7
    .globl accu_rdp_dense_fill_trace
accu_rdp_dense_fill_trace:
#ifndef DENSE_FIXED_TRAIN
    sw      $t6,0($a0)
    sw      $t7,4($a0)
#endif
    xor     $t0,$t0,$t5
    or      $v1,$v1,$t0
    subu    $t0,$t7,$t6
    sltu    $t1,$t2,$t0
    beqz    $t1,1f
     addu   $a3,$a3,$t0
    move    $t2,$t0
1:  subu    $t0,$t6,$a1
    sltu    $t1,$t3,$t0
    beqz    $t1,2f
     nop
    move    $t3,$t0
2:  sltu    $t1,$t0,$gp
    bnez    $t1,3f
     nop
    bnez    $t4,4f
     addiu  $t9,$v0,-1
    move    $t8,$t9
4:  addiu   $t4,$t4,1
3:  addiu   $t0,$v0,-1
    bnez    $t0,5f
     nop
    sw      $t6,DF_FIRST_OPEN($s0)
    sw      $t7,DF_FIRST_CLOSE($s0)
5:  move    $t0,$s4
    move    $s4,$s5
    move    $s5,$t0
    move    $t0,$s6
    move    $s6,$s7
    move    $s7,$t0
#ifdef DENSE_FIXED_TRAIN
    bne     $v0,$a2,.Lslot
#else
    addiu   $a0,$a0,8
    bne     $a0,$a2,.Lslot
#endif
     addu   $a1,$a1,$gp

    sw      $t6,DF_LAST_OPEN($s0)
    sw      $t7,DF_LAST_CLOSE($s0)
    sw      $v0,DF_WORK($s0)
    sw      $v1,DF_DATA_OR($s0)
    sw      $a3,DF_SUM($s0)
    sw      $t2,DF_PEAK($s0)
    sw      $t3,DF_GATE_PEAK($s0)
    sw      $t4,DF_GATE_MISSES($s0)
    sw      $t8,DF_GATE_FIRST($s0)
    sw      $t9,DF_GATE_LAST($s0)

#ifndef DENSE_FIXED_TRAIN
    /* No MMIO polling or RI sampling between the offer and the final
       demand. Keep the first post-train CURRENT and MI reads separate. */
    count   $t0
    lw      $t1,8($s1)
    count   $t2
    count   $t3
    lw      $t4,8($s3)
    count   $t5
    lw      $t6,16($s2)
    lw      $t7,12($s1)
    lw      $t8,4($s1)
    count   $t9
    sw      $t0,DF_CUT+PS_CUR_LO($s0)
    sw      $t1,DF_CUT+PS_CURRENT($s0)
    sw      $t2,DF_CUT+PS_CUR_HI($s0)
    sw      $t3,DF_CUT+PS_MI_LO($s0)
    sw      $t4,DF_CUT+PS_MI($s0)
    sw      $t5,DF_CUT+PS_MI_HI($s0)
    sw      $t6,DF_CUT+PS_BEAM($s0)
    sw      $t7,DF_CUT+PS_STATUS($s0)
    sw      $t8,DF_CUT+PS_END($s0)
    sw      $t9,DF_CUT+PS_CLOSE($s0)
#endif

    sw      $s5,DF_LAST_I($s0)
    sw      $s7,DF_LAST_D($s0)
    tag 0x04,$s5,DF_TAG_POST
    tag 0x05,$s7,DF_TAG_POST+4
#ifdef DENSE_DISCARD_FINAL
    /* VR4300 CACHE Hit_Invalidate_D discards the final hit-store.
       Sample it while resident, before the caller can replace the tag. */
    lw      $t0,4($s7)
    cache   0x11,0($s7)
    sw      $t0,DF_BACKING_BEFORE($s0)
#elif !defined(DENSE_FIXED_TRAIN)
    lw      $t2,DF_D0($s0)
    lw      $t3,DF_D1($s0)
    lui     $t0,0x2000
    or      $t2,$t2,$t0
    or      $t3,$t3,$t0
    lw      $t0,4($t2)
    lw      $t1,4($t3)
    sw      $t0,DF_BACKING_BEFORE($s0)
    sw      $t1,DF_BACKING_BEFORE+4($s0)
    cache   0x15,0($s7)
    sync
    lw      $t0,4($t2)
    lw      $t1,4($t3)
    sw      $t0,DF_BACKING_AFTER($s0)
    sw      $t1,DF_BACKING_AFTER+4($s0)
#endif
#ifdef DENSE_MID_AGE
    /* Observe from the same warmed image as the train. Keep the endpoint
       state in registers and use only warmed scratch for the midpoint. */
    lw      $s4,DF_OFFER+4($s0)
    lw      $a0,DF_OFFER($s0)
    lw      $s6,DF_END($s0)
    li      $s5,DENSE_MID_AGE
    li      $s7,PRESS_LIMIT
    addu    $s5,$s5,$s4
    addu    $s7,$s7,$s4
    move    $a3,$a0
    move    $a2,$zero
    move    $v1,$zero
    move    $a1,$zero
    move    $v0,$zero

    .balign 32
    gate    $s5
    lw      $t2,8($s1)
    or      $t2,$t2,$zero
    count   $t4
    sw      $t0,DF_CRP_MID($s0)
    sw      $t2,DF_CRP_MID+4($s0)
    sw      $t4,DF_CRP_MID+8($s0)
    count   $t6
    lw      $t5,8($s3)
    count   $t7
    lw      $t8,16($s2)
    lw      $t9,12($s1)
    sw      $t6,DF_CRP_MID+12($s0)
    sw      $t5,DF_CRP_MID+16($s0)
    sw      $t7,DF_CRP_MID+20($s0)
    sw      $t8,DF_CRP_MID+24($s0)
    sw      $t9,DF_CRP_MID+28($s0)
    move    $t3,$t0
    b       .Lcrossed_update_current
     addiu  $s5,$s5,DF_CRP_TAIL_STEP

    .balign 32
.Lcrossed_tail:
    gate    $s5
    move    $t3,$t0
    lw      $t2,8($s1)
    count   $t4
    count   $t6
    lw      $t5,8($s3)
    count   $t7
    addiu   $s5,$s5,DF_CRP_TAIL_STEP
.Lcrossed_update_current:
    bnez    $a2,.Lcrossed_update_irq
     nop
    bne     $t2,$s6,.Lcrossed_still_current
     nop
    move    $a1,$t3
    b       .Lcrossed_update_irq
     move   $a2,$t4
.Lcrossed_still_current:
    move    $a0,$t3
.Lcrossed_update_irq:
    bnez    $v1,.Lcrossed_next
     andi   $t5,$t5,0x20
    beqz    $t5,.Lcrossed_no_irq
     nop
    move    $v0,$t6
    b       .Lcrossed_next
     move   $v1,$t7
.Lcrossed_no_irq:
    move    $a3,$t6
.Lcrossed_next:
    subu    $t0,$s5,$s7
    bgez    $t0,.Lcrossed_done
     sltu   $t0,$zero,$a2
    sltu    $t1,$zero,$v1
    and     $t0,$t0,$t1
    beqz    $t0,.Lcrossed_tail
     nop
.Lcrossed_done:
    sw      $a0,DF_CRP_TERMINAL($s0)
    sw      $a1,DF_CRP_TERMINAL+4($s0)
    sw      $a2,DF_CRP_TERMINAL+8($s0)
    sw      $a3,DF_CRP_IRQ($s0)
    sw      $v0,DF_CRP_IRQ+4($s0)
    sw      $v1,DF_CRP_IRQ+8($s0)
#endif

.Lreturn:
    lw      $t0,DF_TAG_SAVE($s0)
    lw      $t1,DF_TAG_SAVE+4($s0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    nop
    nop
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
    .space DF_CODE_BYTES-(.-accu_rdp_dense_fill_image)
    .size accu_rdp_dense_fill_image,.-accu_rdp_dense_fill_image
    .set pop
