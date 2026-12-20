#include "rdp_retained_z_layout.h"

    .set push
    .set noat
    .set noreorder
    .section .rodata.rdp_retained_z_image,"a",@progbits
    .balign 32
    .globl accu_retained_z_sampler
accu_retained_z_sampler:
    addiu   $sp,$sp,-64
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    move    $s0,$a0
    lui     $s1,0xa440
    bal     1f
     lui    $s2,0xa410
1:  addiu   $t0,$ra,.Lhot-1b
    addiu   $t1,$ra,.Lend-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop

    .macro wait_age offset
    addiu   $t0,$s3,\offset
1:  mfc0    $t1,$9
    subu    $t1,$t1,$t0
    bltz    $t1,1b
     nop
    .endm

    .balign 32
.Lhot:
    mfc0    $t7,$9
    li      $t8,2000000
    addu    $t7,$t7,$t8
    move    $t4,$zero
    li      $t5,RZA_BEAM-2
    li      $t6,RZA_BEAM
.Ledge:
    mfc0    $t0,$9
    lw      $t1,16($s1)
    mfc0    $t2,$9
    andi    $t1,$t1,0x3ff
    beq     $t1,$t5,.Lprevious
     nop
    bne     $t1,$t6,.Lcheck_time
     nop
    bnez    $t4,.Lopened
     nop
.Lcheck_time:
    subu    $t8,$t2,$t7
    bltz    $t8,.Ledge
     nop
    b       .Lreturn
     li     $v0,1
.Lprevious:
    b       .Lcheck_time
     move   $t4,$t0

.Lopened:
    move    $s3,$t2
    sw      $t4,RZA_EDGE($s0)
    sw      $t2,RZA_EDGE+4($s0)
    sw      $t1,RZA_BEAM_BEFORE($s0)
    lw      $t2,RZA_START($s0)
    lw      $t3,RZA_SETUP_END($s0)
    /* Keep the first setup-only END and the draw END at fixed ages.
       See the N64 Programming Manual §12.2.2 for FullSync/MI.DP. */
    wait_age RZA_FIRST
    mfc0    $t0,$9
    sw      $t2,0($s2)
    sync
    mfc0    $t1,$9
    sw      $t3,4($s2)
    sync
    mfc0    $t2,$9
    sw      $t0,RZA_START_OFFER($s0)
    sw      $t1,RZA_START_OFFER+4($s0)
    sw      $t1,RZA_SETUP_OFFER($s0)
    sw      $t2,RZA_SETUP_OFFER+4($s0)

    wait_age RZA_PRE
    mfc0    $t0,$9
    lw      $t1,8($s2)
    lw      $t2,12($s2)
    lui     $t3,0xa430
    lw      $t3,8($t3)
    mfc0    $t4,$9
    sw      $t0,RZA_PRE_COUNT($s0)
    sw      $t4,RZA_PRE_COUNT+4($s0)
    sw      $t1,RZA_PRE_CURRENT($s0)
    sw      $t2,RZA_PRE_STATUS($s0)
    sw      $t3,RZA_PRE_MI($s0)
    lw      $t2,RZA_DRAW_END($s0)
    lw      $a1,RZA_PORT($s0)
    lw      $a2,RZA_MASK($s0)
    lw      $a3,RZA_MATCH($s0)
    wait_age RZA_SECOND
    mfc0    $t0,$9
    sw      $t2,4($s2)
    sync
    mfc0    $t1,$9
    sw      $t0,RZA_DRAW_OFFER($s0)
    sw      $t1,RZA_DRAW_OFFER+4($s0)

    addiu   $s3,$t1,RZA_POLL
    li      $t8,800000
    addu    $t8,$t8,$t1
    move    $s4,$zero
    move    $s5,$zero
    move    $s6,$zero
    move    $t7,$zero
.Lpoll_gate:
    mfc0    $t0,$9
    subu    $t0,$t0,$s3
    bltz    $t0,.Lpoll_gate
     nop
    mfc0    $t0,$9
    lw      $t1,0($a1)
    mfc0    $t2,$9
    and     $t3,$t1,$a2
    beq     $t3,$a3,.Lseen
     addiu  $t7,$t7,1
    move    $s4,$t0
    move    $s5,$t2
    move    $s6,$t1
    subu    $t3,$t2,$t8
    bltz    $t3,.Lpoll_gate
     addiu  $s3,$s3,RZA_POLL
    sw      $s4,RZA_BELOW($s0)
    sw      $s5,RZA_BELOW+4($s0)
    sw      $s6,RZA_BELOW+8($s0)
    sw      $t7,RZA_POLLS($s0)
    b       .Lreturn
     li     $v0,2
.Lseen:
    sw      $s4,RZA_BELOW($s0)
    sw      $s5,RZA_BELOW+4($s0)
    sw      $s6,RZA_BELOW+8($s0)
    sw      $t0,RZA_POSITIVE($s0)
    sw      $t2,RZA_POSITIVE+4($s0)
    sw      $t1,RZA_POSITIVE+8($s0)
    sw      $t7,RZA_POLLS($s0)
    lw      $t0,16($s1)
    sw      $t0,RZA_BEAM_AFTER($s0)
    move    $v0,$zero
.Lreturn:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .balign 32
.Lend:
    .org accu_retained_z_sampler+RZA_CODE_BYTES
    .set pop
