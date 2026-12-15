#include "rdp_isolated_fill_layout.h"
#include "rdp_cache_pressure_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.85.isolated_fill_image,"a",@progbits
    .balign 32
    .globl accu_rdp_isolated_fill_image
accu_rdp_isolated_fill_image:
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
    bgezal  $zero,1f
     nop
1:  addiu   $t0,$ra,.Lhot-1b
    addiu   $t1,$ra,.Lhot_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    sltu    $t2,$t0,$t1
    bnez    $t2,2b
     nop

    .macro gate stamp
1:  mfc0    $t0,$9
    subu    $t1,$t0,\stamp
    bltz    $t1,1b
     nop
    .endm

    .macro tag op,addr,dest
    cache   \op,0(\addr)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,\dest($s6)
    .endm

    .balign 32
.Lhot:
    lui     $s1,0xa440
    lui     $s2,0xa410
    lui     $s3,0xa430
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,IF_SAVE_LO($s0)
    sw      $t1,IF_SAVE_HI($s0)
    move    $t0,$s0
    addiu   $t1,$s0,IF_LIVE_BYTES
1:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    sltu    $t2,$t0,$t1
    bnez    $t2,1b
     nop

    lw      $s4,IF_SEED_I($s0)
    lw      $s5,IF_SEED_D($s0)
    addiu   $s6,$s0,IF_SLOT
    lw      $s7,IF_COUNT($s0)
    lw      $fp,IF_DIRTY($s0)
    li      $gp,IF_MARK
.Lprime:
    jalr    $s4
     or     $v0,$zero,$zero
    lw      $t0,0($s5)
    beqz    $fp,1f
     nop
    sw      $gp,4($s5)
1:  tag 0x04,$s4,IFS_PRE_I
    tag 0x05,$s5,IFS_PRE_D
    addiu   $s4,$s4,32
    addiu   $s5,$s5,16
    addiu   $s7,$s7,-1
    bnez    $s7,.Lprime
     addiu  $s6,$s6,IF_SLOT_BYTES

    mfc0    $a2,$9
    lw      $t2,16($s1)
    move    $t9,$a2
    ori     $t6,$zero,PRESS_BEAM-2
    ori     $t7,$zero,PRESS_BEAM
    li      $t8,IF_LIMIT
.Lline:
    mfc0    $t0,$9
    lw      $t3,16($s1)
    mfc0    $t1,$9
    andi    $t4,$t2,0x3fe
    xor     $t4,$t4,$t6
    andi    $t5,$t3,0x3fe
    xor     $t5,$t5,$t7
    or      $t4,$t4,$t5
    beqz    $t4,.Lbeam
     subu   $t4,$t1,$a2
    sltu    $t4,$t4,$t8
    beqz    $t4,.Lrestore
     move   $t2,$t3
    b       .Lline
     move   $t9,$t0
.Lbeam:
    sw      $t2,IF_EDGE($s0)
    sw      $t3,IF_EDGE+4($s0)
    sw      $t9,IF_EDGE+8($s0)
    sw      $t1,IF_EDGE+12($s0)
    addiu   $a1,$t1,PRESS_LAUNCH
    lw      $t2,IF_START($s0)
    lw      $t3,IF_END($s0)
    sw      $t2,0($s2)
    sync
    gate    $a1
    mfc0    $t0,$9
    sw      $t3,4($s2)
    sync
    mfc0    $fp,$9
    sw      $t0,IF_OFFER($s0)
    sw      $fp,IF_OFFER+4($s0)
    addiu   $a1,$fp,384
    bal     .Lsnapshot
     addiu  $a0,$s0,IF_CUT
    addiu   $a1,$fp,2048
    bal     .Lsnapshot
     addiu  $a0,$s0,IF_CUT+IF_CUT_BYTES

    lw      $t0,IF_AGE($s0)
    addu    $a2,$fp,$t0
    addiu   $a1,$a2,-384
    bal     .Lsnapshot
     addiu  $a0,$s0,IF_CUT+2*IF_CUT_BYTES

    lw      $s4,IF_I($s0)
    lw      $s5,IF_D($s0)
    lw      $s7,IF_COUNT($s0)
    lw      $gp,IF_STEP($s0)
    addiu   $s6,$s0,IF_SLOT
    move    $v0,$zero
    move    $a1,$a2
    .balign 32
.Ldemand:
    beqz    $gp,.Lopen
     addiu  $t5,$a1,-IF_BEAM_LEAD
    gate    $t5
    mfc0    $t0,$9
    lw      $t1,16($s1)
    mfc0    $t2,$9
    sw      $t0,IFS_BEAM_LO($s6)
    sw      $t1,IFS_BEAM($s6)
    sw      $t2,IFS_BEAM_HI($s6)
.Lopen:
    gate    $a1
    mfc0    $t6,$9
    jalr    $s4
     nop
    lw      $t3,0($s5)
    xori    $t3,$t3,IF_DEP
    mfc0    $t7,$9
    sw      $a1,IFS_GATE($s6)
    sw      $t6,IFS_OPEN($s6)
    sw      $t7,IFS_CLOSE($s6)
    sw      $t3,IFS_DATA($s6)
    addiu   $s4,$s4,32
    addiu   $s5,$s5,16
    addiu   $s6,$s6,IF_SLOT_BYTES
    addiu   $s7,$s7,-1
    beqz    $s7,.Lcuts
     nop
    bnez    $gp,.Ldemand
     addu   $a1,$a1,$gp
    b       .Ldemand
     addiu  $a1,$t7,IF_SHORT_GAP

.Lcuts:
    sw      $v0,IF_DONE($s0)
    /* The post apertures follow planned work, including the recovery
       margin for the two-request case, so traffic cannot move the cuts. */
    lw      $t0,IF_COUNT($s0)
    addiu   $t0,$t0,-1
    bnez    $gp,1f
     sll    $t1,$t0,13
    sll     $t1,$t0,7
1:  addu    $a2,$a2,$t1
    addiu   $a1,$a2,512
    bal     .Lsnapshot
     addiu  $a0,$s0,IF_CUT+3*IF_CUT_BYTES
    addiu   $a1,$a2,2048
    bal     .Lsnapshot
     addiu  $a0,$s0,IF_CUT+4*IF_CUT_BYTES

    lw      $t0,IF_DRAW($s0)
    beqz    $t0,.Ltags
     nop
    li      $t0,IF_POLL_AGE
    addu    $a1,$fp,$t0
    li      $s7,IF_LIMIT
    addu    $s7,$fp,$s7
    lw      $a3,IF_END($s0)
    addiu   $s4,$s0,IF_CURRENT
    addiu   $s5,$s0,IF_IRQ

.Lend_wait:
    gate    $a1
    lw      $t0,IFE_FIRST_HI($s4)
    bnez    $t0,.Lcheck_mi
     nop
    mfc0    $t0,$9
    lw      $t1,8($s2)
    mfc0    $t2,$9
    beq     $t1,$a3,.Lcurrent_now
     nop
    sw      $t0,IFE_PRE_LO($s4)
    sw      $t1,IFE_PRE_VALUE($s4)
    b       .Lcheck_mi
     sw     $t2,IFE_PRE_HI($s4)
.Lcurrent_now:
    move    $a0,$s4
    bal     .Lremember
     nop
.Lcheck_mi:
    lw      $t0,IFE_FIRST_HI($s5)
    bnez    $t0,.Lagain
     nop
    mfc0    $t0,$9
    lw      $t1,8($s3)
    mfc0    $t2,$9
    andi    $t3,$t1,0x20
    bnez    $t3,.Lirq_now
     nop
    sw      $t0,IFE_PRE_LO($s5)
    sw      $t1,IFE_PRE_VALUE($s5)
    b       .Lagain
     sw     $t2,IFE_PRE_HI($s5)
.Lirq_now:
    move    $a0,$s5
    bal     .Lremember
     nop
.Lagain:
    lw      $t0,IFE_FIRST_HI($s4)
    lw      $t1,IFE_FIRST_HI($s5)
    sltu    $t0,$zero,$t0
    sltu    $t1,$zero,$t1
    and     $t0,$t0,$t1
    bnez    $t0,.Ltags
     nop
    subu    $t0,$a1,$s7
    bltz    $t0,.Lend_wait
     addiu  $a1,$a1,IF_POLL_STEP

.Ltags:
    lw      $s4,IF_I($s0)
    lw      $s5,IF_D($s0)
    lw      $s7,IF_COUNT($s0)
    addiu   $s6,$s0,IF_SLOT
    lui     $gp,0x2000
1:  tag 0x04,$s4,IFS_POST_I
    tag 0x05,$s5,IFS_POST_D
    or      $t0,$s5,$gp
    lw      $t1,IF_D_ALIAS+4($t0)
    sw      $t1,IFS_BACKING($s6)
    addiu   $s4,$s4,32
    addiu   $s5,$s5,16
    addiu   $s7,$s7,-1
    bnez    $s7,1b
     addiu  $s6,$s6,IF_SLOT_BYTES

.Lrestore:
    lw      $t0,IF_SAVE_LO($s0)
    lw      $t1,IF_SAVE_HI($s0)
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

.Lsnapshot:
    gate    $a1
    mfc0    $t0,$9
    lw      $t1,8($s2)
    mfc0    $t2,$9
    mfc0    $t3,$9
    lw      $t4,8($s3)
    mfc0    $t5,$9
    lw      $t6,16($s1)
    lw      $t7,12($s2)
    mfc0    $t8,$9
    sw      $a1,IFC_GATE($a0)
    sw      $t0,IFC_CURRENT_LO($a0)
    sw      $t1,IFC_CURRENT($a0)
    sw      $t2,IFC_CURRENT_HI($a0)
    sw      $t3,IFC_MI_LO($a0)
    sw      $t4,IFC_MI($a0)
    sw      $t5,IFC_MI_HI($a0)
    sw      $t6,IFC_BEAM($a0)
    sw      $t7,IFC_STATUS($a0)
    jr      $ra
     sw     $t8,IFC_CLOSE($a0)

.Lremember:
    lw      $t3,16($s1)
    mfc0    $t4,$9
    sw      $t0,IFE_FIRST_LO($a0)
    sw      $t1,IFE_FIRST_VALUE($a0)
    sw      $t2,IFE_FIRST_HI($a0)
    sw      $t3,IFE_BEAM($a0)
    jr      $ra
     sw     $t4,IFE_CLOSE($a0)
    .balign 32
.Lhot_end:
    .space IF_CODE_BYTES-(.-accu_rdp_isolated_fill_image)
    .size accu_rdp_isolated_fill_image,.-accu_rdp_isolated_fill_image
    .set pop
