#include "rdp_pressure_vertical_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_vp_image, accu_vp_image_end, accu_vp_offer, accu_vp_group, accu_vp_target
accu_vp_image:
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
    move    $s0,$a0
    bal     1f
     nop
1:  addiu   $t0,$ra,.Lhot-1b
    addiu   $t1,$ra,accu_vp_image_end-1b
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

    .macro tag op,addr,offset,record
    cache   \op,\offset(\addr)
    nop
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,\record($s0)
    .endm

    .balign 32
.Lhot:
    lui     $s1,0xa410
    lui     $s2,0xa440
    lui     $s3,0xa430
    lw      $s4,VP_I0($s0)
    lw      $s5,VP_I1($s0)
    lw      $s6,VP_D0($s0)
    lw      $s7,VP_D1($s0)
    lw      $gp,VP_SINK($s0)
    lw      $fp,VP_DIRTY($s0)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,VP_SAVED_LO($s0)
    sw      $t1,VP_SAVED_HI($s0)
    move    $t0,$s0
    addiu   $t1,$s0,VP_LIVE_BYTES
1:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    sltu    $t3,$t0,$t1
    bnez    $t3,1b
     nop

    /* Prime the opposite I and D tags and the disjoint store sink. The
       store to the first opposite line makes the first conflict dirty. */
    jalr    $s5
     move   $v0,$zero
    lw      $t0,0($gp)
    lw      $t0,0($s7)
    lw      $t1,16($s7)
    lw      $t2,32($s7)
    xor     $t0,$s7,$gp
    and     $t0,$t0,$fp
    xor     $t0,$t0,$gp
    sw      $zero,4($t0)
    tag     0x04,$s5,0,VP_PRE_TAGS
    tag     0x05,$s7,0,VP_PRE_TAGS+4
    tag     0x05,$s7,16,VP_PRE_TAGS+8
    tag     0x05,$s7,32,VP_PRE_TAGS+12

    count   $a1
    lw      $t2,16($s2)
    move    $t9,$a1
    lw      $t7,VP_LINE($s0)
    addiu   $t6,$t7,-2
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
    beqz    $t4,.Lexit
     move   $t2,$t3
    b       .Lline
     move   $t9,$t0
.Lbeam:
    sw      $t2,VP_PREVIOUS($s0)
    sw      $t3,VP_BEAM($s0)
    sw      $t9,VP_BEAM_LO($s0)
    sw      $t1,VP_BEAM_HI($s0)
    addiu   $a1,$t1,PRESS_LAUNCH
    lw      $t2,VP_START($s0)
    lw      $t3,VP_END($s0)
    sw      $t2,0($s1)
    sync
    gate    $a1
    count   $t0
accu_vp_offer:
    sw      $t3,4($s1)
    sync
    count   $t1
    sw      $t0,VP_OFFER_LO($s0)
    sw      $t1,VP_OFFER_HI($s0)
    addiu   $a1,$t1,VP_FIRST_AGE-VP_GROUP_PERIOD
    addiu   $a0,$s0,VP_TAPS
    gate    $a1
    bal     .Lsample
     nop
    addiu   $a0,$a0,PRESS_SNAPSHOT_BYTES
    addiu   $a1,$a1,VP_GROUP_PERIOD
    move    $v0,$zero
    move    $v1,$zero
    move    $a2,$zero
    li      $a3,PRESS_DATA

    .balign 32
accu_vp_group:
    gate    $a1
    count   $t6
    jalr    $s4
     nop
    lw      $t0,0($s6)
    lw      $t1,16($s6)
    lw      $t2,32($s6)
    xor     $t3,$s6,$gp
    and     $t3,$t3,$fp
    xor     $t3,$t3,$gp
    sw      $v0,4($t3)
    count   $t7
    xor     $t0,$t0,$a3
    xor     $t1,$t1,$a3
    xor     $t2,$t2,$a3
    or      $v1,$v1,$t0
    or      $v1,$v1,$t1
    or      $v1,$v1,$t2
    subu    $t0,$t6,$a1
    sltiu   $t0,$t0,VP_GROUP_PERIOD
    xori    $t0,$t0,1
    addu    $a2,$a2,$t0
    addiu   $t0,$v0,-1
    bnez    $t0,1f
     nop
    sw      $t6,VP_FIRST_OPEN($s0)
    sw      $t7,VP_FIRST_CLOSE($s0)
1:  move    $t0,$s4
    move    $s4,$s5
    move    $s5,$t0
    move    $t0,$s6
    move    $s6,$s7
    move    $s7,$t0
    addiu   $a1,$a1,VP_GROUP_PERIOD
    sltiu   $t0,$v0,VP_GROUPS
    beqz    $t0,.Lwork_done
     andi   $t0,$v0,63
    bnez    $t0,.Lbetween_groups
     nop
    /* Mid-burst snapshots use the same fixed count gates in all arms.
       Sample a half-period ahead of the next scheduled group. */
    addiu   $a1,$a1,-VP_GROUP_PERIOD/2
    gate    $a1
    bal     .Lsample
     nop
    addiu   $a0,$a0,PRESS_SNAPSHOT_BYTES
    b       accu_vp_group
     addiu  $a1,$a1,VP_GROUP_PERIOD/2
.Lbetween_groups:
    andi    $t0,$v0,VP_FINE_GROUPS-1
    bnez    $t0,accu_vp_group
     nop
    addiu   $a1,$a1,-VP_FINE_LEAD
    gate    $a1
    bal     .Lfine_cursor
     nop
    b       accu_vp_group
     addiu  $a1,$a1,VP_FINE_LEAD
.Lwork_done:
    sw      $t6,VP_LAST_OPEN($s0)
    sw      $t7,VP_LAST_CLOSE($s0)
    sw      $v0,VP_COMPLETED($s0)
    sw      $v1,VP_DATA_ERRORS($s0)
    sw      $a2,VP_LATE_GROUPS($s0)
    gate    $a1
    bal     .Lsample
     nop
    addiu   $a0,$a0,PRESS_SNAPSHOT_BYTES
    /* A second fixed post-burst cut makes the beam transition visible
       even when one of the preceding reads brackets the exact edge. */
    addiu   $a1,$a1,VP_ENDPOINT_STEP
    gate    $a1
    bal     .Lsample
     nop

    lw      $t0,VP_OFFER_HI($s0)
    li      $a2,VP_TIMEOUT
    addu    $a2,$a2,$t0
    move    $a0,$zero
.Lends:
    lw      $t0,VP_CURSOR_EDGE+VE_CLOSE($s0)
    lw      $t1,VP_MI_EDGE+VE_CLOSE($s0)
    beqz    $t0,1f
     nop
    bnez    $t1,.Ltags
     nop
1:  addiu   $a1,$a1,VP_ENDPOINT_STEP
    subu    $t0,$a1,$a2
    bgez    $t0,.Ltags
     nop
    gate    $a1
    bal     .Lsample
     nop
    b       .Lends
     nop

/* This fixed, light observer sharpens the in-burst CURRENT bounds.
   It uses the same opening and closing stamps as the full cuts. */
.Lfine_cursor:
    count   $t0
    lw      $t1,8($s1)
    count   $t2
    lw      $t6,16($s2)
    lw      $t7,VP_CURSOR_EDGE+VE_CLOSE($s0)
    bnez    $t7,.Lsample_return
     lw     $t8,VP_END($s0)
    bne     $t1,$t8,1f
     nop
    sw      $t0,VP_CURSOR_EDGE+VE_OPEN($s0)
    sw      $t2,VP_CURSOR_EDGE+VE_CLOSE($s0)
    b       .Lsample_return
     sw     $t6,VP_CURSOR_EDGE+VE_BEAM($s0)
1:  b       .Lsample_return
     sw     $t0,VP_CURSOR_EDGE+VE_CLEAR($s0)

/* Samples preserve the group count, addresses, and gate. Record the two
   endpoint brackets independently. a0 is zero for unstored wait polls. */
.Lsample:
    count   $t0
    lw      $t1,8($s1)
    count   $t2
    count   $t3
    lw      $t4,8($s3)
    count   $t5
    lw      $t6,16($s2)
    lw      $t7,VP_CURSOR_EDGE+VE_CLOSE($s0)
    bnez    $t7,.Lsample_mi
     lw     $t8,VP_END($s0)
    bne     $t1,$t8,1f
     nop
    sw      $t0,VP_CURSOR_EDGE+VE_OPEN($s0)
    sw      $t2,VP_CURSOR_EDGE+VE_CLOSE($s0)
    b       .Lsample_mi
     sw     $t6,VP_CURSOR_EDGE+VE_BEAM($s0)
1:  sw      $t0,VP_CURSOR_EDGE+VE_CLEAR($s0)
.Lsample_mi:
    lw      $t7,VP_MI_EDGE+VE_CLOSE($s0)
    bnez    $t7,.Lstore_sample
     andi   $t8,$t4,0x20
    beqz    $t8,2f
     nop
    sw      $t3,VP_MI_EDGE+VE_OPEN($s0)
    sw      $t5,VP_MI_EDGE+VE_CLOSE($s0)
    b       .Lstore_sample
     sw     $t6,VP_MI_EDGE+VE_BEAM($s0)
2:  sw      $t3,VP_MI_EDGE+VE_CLEAR($s0)
.Lstore_sample:
    beqz    $a0,.Lsample_return
     nop
    lw      $t7,12($s1)
    lw      $t8,4($s1)
    count   $t9
    sw      $t0,PS_CUR_LO($a0)
    sw      $t1,PS_CURRENT($a0)
    sw      $t2,PS_CUR_HI($a0)
    sw      $t3,PS_MI_LO($a0)
    sw      $t4,PS_MI($a0)
    sw      $t5,PS_MI_HI($a0)
    sw      $t6,PS_BEAM($a0)
    sw      $t7,PS_STATUS($a0)
    sw      $t8,PS_END($a0)
    sw      $t9,PS_CLOSE($a0)
    sw      $a1,PS_GATE($a0)
.Lsample_return:
    jr      $ra
     nop

.Ltags:
    sw      $s5,VP_LAST_I($s0)
    sw      $s7,VP_LAST_D($s0)
    tag     0x04,$s5,0,VP_POST_TAGS
    tag     0x05,$s7,0,VP_POST_TAGS+4
    tag     0x05,$s7,16,VP_POST_TAGS+8
    tag     0x05,$s7,32,VP_POST_TAGS+12
    lw      $t2,VP_D0($s0)
    lw      $t3,VP_D1($s0)
    lui     $t0,0x2000
    or      $t2,$t2,$t0
    or      $t3,$t3,$t0
    lw      $t0,4($t2)
    lw      $t1,4($t3)
    sw      $t0,VP_BACKING($s0)
    sw      $t1,VP_BACKING+4($s0)
    cache   0x19,0($s7)
    sync
.Lexit:
    lw      $t0,VP_SAVED_LO($s0)
    lw      $t1,VP_SAVED_HI($s0)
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
    .balign 32,0
accu_vp_image_end:

accu_vp_target:
    addiu   $v0,$v0,1
    jr      $ra
     nop
    .space 32-(.-accu_vp_target)
    .set pop
