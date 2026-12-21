#include "pi_grant_layout.h"

    .set noreorder
    .section .rodata.accu64.after_scopes.final.126.pi_grant_launch,"a",@progbits
    .balign 32
    .globl accu_pi_grant_launch, accu_pi_grant_store
accu_pi_grant_launch:
    /* a0 = live parameters and result, a1 = this image, a2 = the
       existing Cause sampler, a3 = fixed cached stack top. */
    move    $t0,$sp
    addiu   $sp,$a3,-80
    sd      $t0,0($sp)
    sd      $ra,8($sp)
    sd      $s0,16($sp)
    sd      $s1,24($sp)
    sd      $s2,32($sp)
    sd      $s3,40($sp)
    sd      $s4,48($sp)
    sd      $s5,56($sp)
    sd      $s6,64($sp)
    sd      $s7,72($sp)
    move    $s0,$a0
    move    $s1,$a2
    addiu   $t0,$a1,PIG_CODE_BYTES
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t0,1b
     nop
    sync
    /* Warm the existing Cause sampler's stack before accessing the beam. */
    lw      $t0,-48($sp)
    lw      $t0,-32($sp)
    lw      $t0,-16($sp)
    lw      $t7,PIG_LENGTH($s0)
    lw      $a1,PIG_TAP_AGE($s0)
    lw      $a3,PIG_WORD($s0)
    lw      $t4,PIG_BEAM_LIMIT($s0)
    lui     $t8,0xa460
    lui     $t9,0xa440
    mfc0    $t3,$9
    addu    $t4,$t4,$t3
    addiu   $t6,$zero,PIG_LINE-2
2:  mfc0    $t0,$9
    lw      $t1,16($t9)
    andi    $t1,$t1,0x3fe
    beq     $t1,$t6,3f
     move   $s2,$t0
    subu    $t2,$t0,$t4
    bltz    $t2,2b
     nop
    b       7f
     move   $v0,$zero
3:  addiu   $t6,$zero,PIG_LINE
4:  mfc0    $t0,$9
    lw      $t1,16($t9)
    andi    $t1,$t1,0x3fe
    beq     $t1,$t6,5f
     subu   $t2,$t0,$t4
    bltz    $t2,4b
     move   $s2,$t0
    b       7f
     move   $v0,$zero
5:  mfc0    $s3,$9
    addiu   $t4,$s3,PIG_ISSUE_DELAY
    /* Count is half the CPU clock (VR4300 UM §6.3.3). */
6:  mfc0    $t0,$9
    subu    $t2,$t0,$t4
    bltz    $t2,6b
     nop
    lw      $s6,16($t9)
    mfc0    $s4,$9
accu_pi_grant_store:
    sw      $t7,12($t8)
    sync
    mfc0    $s5,$9
    lw      $s7,16($t9)
    addu    $a1,$a1,$s5
    lui     $a2,0x0001
    addu    $a2,$a2,$s5
    jalr    $s1
     addiu  $a0,$s0,PIG_WITNESS

    sw      $s2,PIG_EDGE_LO($s0)
    sw      $s3,PIG_EDGE_HI($s0)
    sw      $s4,PIG_ISSUE_LO($s0)
    sw      $s5,PIG_ISSUE_HI($s0)
    sw      $s6,PIG_BEAM_BEFORE($s0)
    sw      $s7,PIG_BEAM_AFTER($s0)
    addiu   $v0,$zero,1
7:  ld      $t0,0($sp)
    ld      $ra,8($sp)
    ld      $s0,16($sp)
    ld      $s1,24($sp)
    ld      $s2,32($sp)
    ld      $s3,40($sp)
    ld      $s4,48($sp)
    ld      $s5,56($sp)
    ld      $s6,64($sp)
    ld      $s7,72($sp)
    jr      $ra
     move   $sp,$t0
    .org accu_pi_grant_launch + PIG_LAUNCH_BYTES

    .section .rodata.accu64.after_scopes.final.127.pi_phase_launch,"a",@progbits
    .balign 32
    .globl accu_pi_phase_launch
accu_pi_phase_launch:
    /* a0 = Count gate, a1 = WR_LEN, a2 = result.
       Warm this image before acquiring the calling beam anchor. */
    lui     $t1,0xa460
    lui     $t4,0xa440
2:  mfc0    $t2,$9
    subu    $t3,$t2,$a0
    bltz    $t3,2b
     nop
    mfc0    $t5,$9
    lw      $t6,16($t4)
    mfc0    $t7,$9
    sw      $a1,12($t1)
    sync
    mfc0    $t8,$9
    lw      $t9,16($t4)
    mfc0    $v0,$9
    sw      $t5,0($a2)
    sw      $t6,4($a2)
    sw      $t7,8($a2)
    sw      $t8,12($a2)
    sw      $t9,16($a2)
    jr      $ra
     sw     $v0,20($a2)
    .org accu_pi_phase_launch + PIG_PHASE_BYTES

    .section .rodata.accu64.after_scopes.final.127.pi_audio_launch,"a",@progbits
    .balign 32
    .globl accu_pi_audio_launch
accu_pi_audio_launch:
    /* a0 = beam line, a1 = WR_LEN, a2 = witness, a3 = absolute deadline.
       Save registers before warming. Retain the beam and FIFO witnesses
       in registers until the offer and immediate status read complete. */
    addiu   $sp,$sp,-32
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    li      $t0,PIG_PHASE_ADDRESS
    addiu   $t1,$t0,.Laudio_launch_end-accu_pi_audio_launch
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    lui     $t0,0xa440
    addiu   $t1,$a0,-2
2:  lw      $t4,16($t0)
    mfc0    $s0,$9
    andi    $t4,$t4,0x3fe
    beq     $t4,$t1,3f
     subu   $t3,$s0,$a3
    bltz    $t3,2b
     nop
    b       8f
     move   $v0,$zero
3:  addiu   $t2,$s0,4096
4:  mfc0    $t3,$9
    lw      $t4,16($t0)
    mfc0    $s1,$9
    andi    $t4,$t4,0x3fe
    beq     $t4,$a0,5f
     subu   $a3,$s1,$t2
    bltz    $a3,4b
     move   $s0,$t3
    b       8f
     move   $v0,$zero
5:  lui     $t1,0xa450
    lui     $v1,0xa430
    mfc0    $t2,$9
    lw      $t3,8($t1)
    lw      $t4,12($t1)
    lw      $t5,4($t1)
    lw      $t6,12($t1)
    lw      $t7,16($t0)
    lw      $t8,8($v1)
    mfc0    $t9,$9
    addiu   $a3,$s1,PIG_ISSUE_DELAY
    lui     $t1,0xa460
6:  mfc0    $a0,$9
    nop
    subu    $a0,$a0,$a3
    bltz    $a0,6b
     nop
    mfc0    $s2,$9
    lw      $s3,16($t0)
    mfc0    $v1,$9
    sw      $a1,12($t1)
    sync
    mfc0    $a3,$9
    lw      $a1,16($t0)
    mfc0    $v0,$9
    lw      $t0,16($t1)
    sw      $s2,0($a2)
    sw      $s3,4($a2)
    sw      $v1,8($a2)
    sw      $a3,12($a2)
    sw      $a1,16($a2)
    sw      $v0,20($a2)
    sw      $s0,PIG_AUDIO_EDGE($a2)
    sw      $s1,PIG_AUDIO_EDGE+4($a2)
    sw      $t2,PIG_AUDIO_FIFO($a2)
    sw      $t9,PIG_AUDIO_FIFO+4($a2)
    sw      $t3,PIG_AUDIO_FIFO+8($a2)
    sw      $t4,PIG_AUDIO_FIFO+12($a2)
    sw      $t5,PIG_AUDIO_FIFO+16($a2)
    sw      $t6,PIG_AUDIO_FIFO+20($a2)
    sw      $t7,PIG_AUDIO_FIFO+24($a2)
    sw      $t8,PIG_AUDIO_FIFO+28($a2)
    sw      $t0,PIG_AUDIO_BUSY($a2)
    li      $v0,1
8:  ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    jr      $ra
     addiu  $sp,$sp,32
    .balign 32
.Laudio_launch_end:
    .org accu_pi_audio_launch + PIG_AUDIO_PHASE_BYTES
