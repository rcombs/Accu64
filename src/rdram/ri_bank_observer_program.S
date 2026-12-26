#include "ri_bank_observer_layout.h"
#include "cpu/count_phase_gate.inc"

    .section .rodata.ri_bank_observer,"a",@progbits
    .balign 32
    .set push
    .set noreorder
    .set noat
    .globl rbo_image,rbo_first,rbo_second,rbo_shot,rbo_adjacent,rbo_load,rbo_store,rbo_prefix_ri,rbo_prefix_vi

    .macro wait_count deadline,temp
1:  mfc0    \temp,$9
    subu    \temp,\temp,\deadline
    bltz    \temp,1b
     nop
    .endm

    .macro brackets offset,lo,val,hi
    sw      \lo,\offset($s0)
    sw      \val,\offset+4($s0)
    sw      \hi,\offset+8($s0)
    .endm

    .macro observed port,offset
    mfc0    $t0,$9
    lw      $t1,16(\port)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    brackets \offset,$t0,$t1,$t2
    .endm

    .macro pair a,b
    mfc0    \a,$9
    nop
    nop
    mfc0    \b,$9
    .endm

rbo_image:
    move    $t0,$sp
    addiu   $sp,$a0,RBO_STACK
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
    lui     $s1,0xa470
    lui     $s2,0xa440
    lw      $s4,RBO_RESTART($s0)
    li      $s6,RBO_CONTROL
    lw      $s7,RBO_ORIGIN($s0)
    addiu   $t9,$a1,RBO_CODE_BYTES
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t9,1b
     nop
    sync

    /* Select an ordinary line away from either end of the field. */
    mfc0    $v1,$9
    li      $t0,1700000
    addu    $v1,$v1,$t0
2:  mfc0    $k0,$9
    lw      $k1,16($s2)
    andi    $t0,$k1,0x3fe
    addiu   $t0,$t0,-10
    sltiu   $t0,$t0,462
    bnez    $t0,3f
     subu   $t0,$k0,$v1
    bltz    $t0,2b
     nop
    b       .Lfail
     nop
3:  bal     .Lvi_edge
     nop
    brackets RBO_FRAME_BEFORE,$t0,$t1,$t2

    subu    $t2,$t2,$t0
    srl     $t2,$t2,1
    addu    $s3,$t0,$t2
    addiu   $s3,$s3,RBO_PERIOD
    bal     .Lbank_window
     nop
    lw      $a2,RBO_WANT_BANK($s0)
    lui     $t7,1
    and     $t7,$t1,$t7
    beq     $t7,$a2,4f
     nop
    bal     .Lbank_window
     addiu  $s3,$s3,RBO_PERIOD
4:  brackets RBO_PRE,$t0,$t1,$t2
    sw      $a0,RBO_OLD($s0)
    addiu   $s3,$s3,RBO_PERIOD
    bal     .Lbank_window
     nop
    brackets RBO_PRE+12,$t0,$t1,$t2
    sw      $a0,RBO_OLD+4($s0)
    addiu   $s3,$s3,RBO_PERIOD
    bal     .Lbank_window
     nop
    brackets RBO_PRE+24,$t0,$t1,$t2
    sw      $a0,RBO_OLD+8($s0)
    move    $t2,$s3
    beqz    $s4,5f
     addiu  $s3,$t2,RBO_PERIOD
    addiu   $s3,$t2,5*RBO_PERIOD+1450
    addiu   $t3,$t2,640
    wait_count $t3,$t4
    mfc0    $t0,$9
    sw      $zero,0($s2)
    sync
    mfc0    $t1,$9
    sw      $t0,RBO_BLANK($s0)
    sw      $t1,RBO_BLANK+4($s0)
5:
    sw      $s3,RBO_TARGET($s0)
    addiu   $t3,$s3,-500
    wait_count $t3,$t4
    observed $s2,RBO_BLANKED_VI
    addiu   $t3,$s3,-320
    wait_count $t3,$t4
    observed $s1,RBO_BEFORE
    li      $t3,RBO_PRIMER
    lw      $t0,0($t3)
    or      $t0,$t0,$zero

    /* Same issue slots in every intervention. The installer selects
       the two earlier reads and the final opcode independently. */
    lw      $t6,RBO_CUT($s0)
    addu    $s5,$s3,$t6
    sw      $s5,RBO_GATE($s0)
    beqz    $s4,6f
     nop
    blez    $t6,6f
     nop
    bal     .Lresume
     nop
    lw      $t6,RBO_CUT($s0)
6:
    slt     $t3,$t6,$zero
    beqz    $t3,9f
     move   $t4,$s3
    move    $t4,$s5
9:  addiu   $t3,$t4,-120
    wait_count $t3,$t0
    move    $t1,$zero
    mfc0    $t0,$9
rbo_first:
    nop
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    brackets RBO_PREFIX,$t0,$t1,$t2
    addiu   $t3,$t4,-72
    wait_count $t3,$t0
    move    $t1,$zero
    mfc0    $t0,$9
rbo_second:
    nop
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    brackets RBO_PREFIX+12,$t0,$t1,$t2

    lw      $a3,RBO_PHASE($s0)
    /* The six-slot loop and the six-slot store runway retain the
       selected residue. The two setup instructions rotate it. */
    addiu   $a3,$a3,4
    sltiu   $t0,$a3,6
    addiu   $t0,$t0,-1
    andi    $t0,$t0,6
    subu    $a3,$a3,$t0
    lw      $a2,RBO_RAM_ENABLED($s0)
    addiu   $t8,$s5,-45
    wait_count $t8,$t0
    bal     7f
     nop
7:  addiu   $t9,$ra,.Lrunway_end-7b
    accu_count_phase_jump $s7
    .rept 5
    nop
    .endr
.Lrunway_end:
    b       .Lshot_wait
     nop

.Lshot_wait:
    addiu   $t8,$s5,-11
    move    $v0,$zero
8:  mfc0    $t0,$9
    nop
    subu    $t0,$t0,$t8
    nop
    bltz    $t0,8b
     nop
    mfc0    $a0,$9
    nop
    nop
    nop
    nop
    nop
    pair $t0,$t1
    .rept 3
    nop
    .endr
    /* A zero cut can issue the restart two instruction slots
       before the load. The common SYNC follows the closing taps. */
rbo_adjacent:
    nop
    mfc0    $t2,$9
rbo_shot:
    nop
    or      $v0,$v0,$zero
    pair $t3,$t4
    nop
    nop
    mfc0    $t5,$9
    sync
    mfc0    $a1,$9
    beqz    $a2,.Lstore_shot
     nop

    /* This matched KSEG1 demand uses its own Count deadline.
       A slow return can move the realized demand opening. */
    li      $v1,RBO_DATA
    addiu   $t9,$s5,22
    wait_count $t9,$a2
    pair $t6,$t7
    .rept 4
    nop
    .endr
    mfc0    $t8,$9
    lw      $v1,0($v1)
    or      $v1,$v1,$zero
    pair $k0,$k1
    nop
    nop
    mfc0    $a3,$9
    sw      $t6,RBO_RAM($s0)
    sw      $t7,RBO_RAM+4($s0)
    sw      $t8,RBO_RAM+8($s0)
    sw      $k0,RBO_RAM+12($s0)
    sw      $k1,RBO_RAM+16($s0)
    sw      $a3,RBO_RAM+20($s0)
    sw      $v1,RBO_RAM+24($s0)
.Lstore_shot:
    sw      $t0,RBO_OPEN($s0)
    sw      $t1,RBO_OPEN+4($s0)
    sw      $t2,RBO_OPEN+8($s0)
    sw      $t3,RBO_CLOSE($s0)
    sw      $t4,RBO_CLOSE+4($s0)
    sw      $t5,RBO_CLOSE+8($s0)
    sw      $v0,RBO_WORD($s0)
    beqz    $s4,.Lconfirm
     lw     $a2,RBO_ADJACENT($s0)
    beqz    $a2,.Llate_resume
     nop
    sw      $a0,RBO_ENABLE($s0)
    b       .Lconfirm
     sw     $a1,RBO_ENABLE+4($s0)
.Llate_resume:
    lw      $t6,RBO_CUT($s0)
    bgez    $t6,.Lconfirm
     nop
    bal     .Lresume
     nop

.Lconfirm:
    /* A preceding probe can defer the restart. Follow the measured
       enable store for the resumed quiet confirmation windows. */
    beqz    $s4,1f
     nop
    lw      $s3,RBO_ENABLE($s0)
1:
    addiu   $t3,$s3,320
    wait_count $t3,$t4
    observed $s1,RBO_AFTER
    addiu   $t3,$s3,RBO_PERIOD/2
    wait_count $t3,$t4
    observed $s1,RBO_MID
    addiu   $s3,$s3,RBO_PERIOD
    bal     .Lbank_window
     nop
    brackets RBO_POST,$t0,$t1,$t2
    sw      $a0,RBO_OLD+12($s0)
    addiu   $s3,$s3,RBO_PERIOD
    bal     .Lbank_window
     nop
    brackets RBO_POST+12,$t0,$t1,$t2
    sw      $a0,RBO_OLD+16($s0)

    mfc0    $k0,$9
    lw      $k1,16($s2)
    bal     .Lvi_edge
     nop
    brackets RBO_FRAME_AFTER,$t0,$t1,$t2
    addiu   $t0,$zero,1
    b       .Lreturn
     sw     $t0,RBO_STATUS($s0)

.Lresume:
    wait_count $s3,$t4
    mfc0    $t0,$9
    sw      $s6,0($s2)
    sync
    mfc0    $t1,$9
    sw      $t0,RBO_ENABLE($s0)
    jr      $ra
     sw     $t1,RBO_ENABLE+4($s0)

    /* Sample both sides of an independently predicted line. */
.Lbank_window:
    addiu   $t3,$s3,-64
    wait_count $t3,$t0
    mfc0    $t0,$9
    lw      $a0,16($s1)
    or      $a0,$a0,$zero
    addiu   $t3,$s3,64
    wait_count $t3,$t2
    lw      $t1,16($s1)
    or      $t1,$t1,$zero
    jr      $ra
     mfc0   $t2,$9

.Lvi_edge:
    mfc0    $v1,$9
    addiu   $v1,$v1,18000
1:  mfc0    $t3,$9
    lw      $t1,16($s2)
    mfc0    $t2,$9
    xor     $t7,$t1,$k1
    andi    $t7,$t7,0x3fe
    bnez    $t7,2f
     move   $t0,$k0
    move    $k0,$t3
    subu    $t7,$t2,$v1
    bltz    $t7,1b
     move   $k1,$t1
    b       .Lfail
     nop
2:  move    $k0,$t3
    jr      $ra
     move   $k1,$t1

.Lfail:
    sw      $s6,0($s2)
    sync
.Lreturn:
    ld      $t0,0($sp)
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
    .org rbo_image+RBO_CODE_BYTES
rbo_load:
    lw      $v0,16($s1)
rbo_store:
    sw      $s6,0($s2)
rbo_prefix_ri:
    lw      $t1,16($s1)
rbo_prefix_vi:
    lw      $t1,16($s2)
    .set pop
