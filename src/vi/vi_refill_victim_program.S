#include "vi_refill_victim_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.vi_refill_victim_image,"a",@progbits
    .balign 32
    .globl accu_vi_refill_victim_image
accu_vi_refill_victim_image:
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
    sd      $fp,72($sp)
    move    $s0,$a0
    move    $s1,$a1
    move    $s2,$a2
    bal     1f
     lui    $s3,0xa440
1:  addiu   $t0,$ra,.Lwarm-1b
    addiu   $t1,$ra,.Lwarm_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    .balign 32
.Lwarm:
    mfc0    $s4,$28
    mfc0    $s5,$29
    lui     $s6,%hi(VRV_CACHED)
    addiu   $s6,$s6,%lo(VRV_CACHED)
    addiu   $t0,$s6,VRV_ALIAS
    cache   0x11,0($s6)
    cache   0x11,16($s6)
    cache   0x11,32($s6)
    cache   0x11,0($t0)
    cache   0x11,16($t0)
    cache   0x11,32($t0)
    andi    $t1,$s2,2
    beqz    $t1,1f
     nop
    move    $t0,$s6
1:
    lw      $t2,0($t0)
    lw      $t2,16($t0)
    lw      $t2,32($t0)
    andi    $t1,$s2,1
    beqz    $t1,1f
     lui    $t2,%hi(VRV_DIRTY_VALUE)
    addiu   $t2,$t2,%lo(VRV_DIRTY_VALUE)
    sw      $t2,4($t0)
1:
    /* TagLo reports both valid D states as 11. Settled backing witnesses
       the dirty case independently of the index/tag. */
    .macro tags offset
    .irp index,0,1,2
    cache   0x05,16*\index($s6)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,\offset+4*\index($s0)
    .endr
    .endm
    tags VRV_PRE_TAGS

    andi    $t0,$s2,VRV_PHASE_FLAG
    bnez    $t0,.Lphase_edge
     nop
    .macro edge from,to,offset
    ori     $a0,$zero,\from
    ori     $a1,$zero,\to
    bal     .Ledge
     nop
    beqz    $v0,.Lreturn
     nop
    sw      $t4,\offset+0($s0)
    sw      $t2,\offset+4($s0)
    sw      $t5,\offset+8($s0)
    sw      $t6,\offset+12($s0)
    sw      $t3,\offset+16($s0)
    sw      $t7,\offset+20($s0)
    .endm
    edge VRV_BEAM-2,VRV_BEAM,VRV_EDGE

    subu    $t0,$t7,$t4
    srl     $t0,$t0,1
    addu    $s7,$t4,$t0
    addu    $s7,$s7,$s1
    sw      $s7,VRV_GATE($s0)
    addiu   $v0,$s7,-VRV_PRIME_LEAD
    andi    $fp,$s2,VRV_GAP_FLAG
    lui     $v1,%hi(VRV_PRIME)
    addiu   $v1,$v1,%lo(VRV_PRIME)
    .macro wait_until deadline
1:  mfc0    $t0,$9
    subu    $t0,$t0,\deadline
    bltz    $t0,1b
     nop
    .endm
    wait_until $v0
    mfc0    $a2,$9
    lw      $a3,0($v1)
    xor     $a3,$a3,$zero
    mfc0    $v1,$9
    wait_until $s7
    b       .Ltimed
     nop

    .org accu_vi_refill_victim_image+VRV_BODY-4
.Ltimed:
    mfc0    $t3,$9
.Lfirst:
    lw      $t4,0($s6)
    xori    $t4,$t4,0xabcd
    mfc0    $t6,$9
    beqz    $fp,.Lsecond_open
     nop
    .rept VRV_GAP_NOPS
    nop
    .endr
.Lsecond_open:
    mfc0    $t7,$9
.Lsecond:
    lw      $t8,16($s6)
    xori    $t8,$t8,0xabcd
    mfc0    $s7,$9
    mfc0    $v0,$9
.Lthird:
    lw      $t9,32($s6)
    xori    $t9,$t9,0xabcd
    mfc0    $fp,$9
    /* No intervening MMIO, cache operation, or result write in the train.
       §4.9 permits a pending victim write after the returning refill. */
    sync
    mfc0    $s1,$9
    sw      $a2,VRV_PRIME_OPEN($s0)
    sw      $v1,VRV_PRIME_CLOSE($s0)
    sw      $a3,VRV_PRIME_VALUE($s0)
    sw      $t3,VRV_STAMPS+0($s0)
    sw      $t6,VRV_STAMPS+4($s0)
    sw      $t7,VRV_STAMPS+8($s0)
    sw      $s7,VRV_STAMPS+12($s0)
    sw      $v0,VRV_STAMPS+16($s0)
    sw      $fp,VRV_STAMPS+20($s0)
    sw      $t4,VRV_VALUES+0($s0)
    sw      $t8,VRV_VALUES+4($s0)
    sw      $t9,VRV_VALUES+8($s0)
    sw      $s1,VRV_ORDERED($s0)
    andi    $t0,$s2,VRV_PHASE_FLAG
    beqz    $t0,1f
     nop
    sw      $k0,VRV_OPEN_PAIR+0($s0)
    sw      $k1,VRV_OPEN_PAIR+4($s0)
1:
    edge VRV_BEAM,VRV_BEAM+2,VRV_AFTER
    tags VRV_POST_TAGS
    ori     $v0,$zero,1
    sw      $v0,VRV_COMPLETE($s0)
.Lreturn:
    mtc0    $s4,$28
    mtc0    $s5,$29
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
    jr      $ra
     addiu  $sp,$sp,80

    /* Preserve full Count/VI_CURRENT brackets across each line edge. */
.Ledge:
    lui     $t1,0x28
    mfc0    $t0,$9
    mfc0    $t4,$9
    lw      $t2,16($s3)
    mfc0    $t5,$9
1:  mfc0    $t6,$9
    lw      $t3,16($s3)
    mfc0    $t7,$9
    andi    $t8,$t2,0x3fe
    xor     $t8,$t8,$a0
    andi    $t9,$t3,0x3fe
    xor     $t9,$t9,$a1
    or      $t8,$t8,$t9
    beqz    $t8,2f
     subu   $t9,$t7,$t0
    move    $t2,$t3
    move    $t4,$t6
    sltu    $t9,$t9,$t1
    bnez    $t9,1b
     move   $t5,$t7
    jr      $ra
     move   $v0,$zero
2:  jr      $ra
     ori    $v0,$zero,1

.Lphase_edge:
    /* From line 190, bracket a fresh VI compare at 192 via IP2. The
       longer VI_CURRENT reads only establish the surrounding beam. */
    edge VRV_BEAM-4,VRV_BEAM-2,VRV_EDGE
    sw      $zero,16($s3)
    /* A scanline takes about 2979 Count with this NTSC geometry. */
    addiu   $t4,$t7,2979-96
    wait_until $t4
    mfc0    $t0,$9
    lw      $t1,16($s3)
    mfc0    $t2,$9
    sw      $t0,VRV_EDGE+0($s0)
    sw      $t1,VRV_EDGE+4($s0)
    sw      $t2,VRV_EDGE+8($s0)
    mfc0    $t1,$13
    andi    $t2,$t1,0x400
    bnez    $t2,.Lreturn
     sw     $t1,VRV_CAUSE_CLEAR($s0)
    addiu   $t4,$t4,256
    mfc0    $t6,$9
1:  mfc0    $t1,$13
    mfc0    $t7,$9
    andi    $t2,$t1,0x400
    bnez    $t2,2f
     subu   $t2,$t7,$t4
    bltz    $t2,1b
     move   $t6,$t7
    b       .Lreturn
     nop
2:  sw      $t1,VRV_CAUSE_RISE($s0)
    sw      $t6,VRV_CAUSE_LO($s0)
    sw      $t7,VRV_CAUSE_HI($s0)
    mfc0    $t0,$9
    lw      $t1,16($s3)
    mfc0    $t2,$9
    sw      $t0,VRV_EDGE+12($s0)
    sw      $t1,VRV_EDGE+16($s0)
    sw      $t2,VRV_EDGE+20($s0)

    subu    $t0,$t7,$t6
    srl     $t0,$t0,1
    addu    $s7,$t6,$t0
    addu    $s7,$s7,$s1
    sw      $s7,VRV_GATE($s0)
    lw      $s1,VRV_ORIGIN($s0)
    addiu   $v0,$s7,-VRV_PHASE_PRIME_LEAD
    andi    $fp,$s2,VRV_GAP_FLAG
    li      $v1,VRV_PRIME
    wait_until $v0
    mfc0    $a2,$9
    lw      $a0,0($v1)
    xor     $a0,$a0,$zero
    mfc0    $v1,$9

    /* Enter the polling line in the required DPC phase. The last poll
       precedes the opening by 14 clocks, so the release picks the first
       eligible phase after the compare-relative settling interval. */
    addiu   $s7,$s7,VRV_PHASE_SETTLE-7
    ori     $a3,$zero,VRV_PHASE
    bal     1f
     nop
1:  addiu   $t9,$ra,.Lphase_runway+20-1b
    accu_count_phase_jump $s1
.Lphase_runway:
    .rept 5
    nop
    .endr
    b       .Lphase_poll
     nop
    .balign 32
.Lphase_poll:
    mfc0    $t0,$9
    nop
    subu    $t0,$t0,$s7
    nop
    bltz    $t0,.Lphase_poll
     nop
    mfc0    $k0,$9
    move    $a3,$a0
    nop
    mfc0    $k1,$9
    nop
    nop
    b       .Ltimed
     nop

    .balign 32
.Lwarm_end:
    .org accu_vi_refill_victim_image+VRV_CODE_BYTES
    .globl accu_vi_refill_victim_pcs
accu_vi_refill_victim_pcs:
    .word .Lfirst-accu_vi_refill_victim_image
    .word .Lsecond-accu_vi_refill_victim_image
    .word .Lthird-accu_vi_refill_victim_image
    .set pop
