#include "rdp_successor_primer_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.81.successor_primer_image,"a",@progbits
    .balign 32
    .globl accu_successor_primer_image
accu_successor_primer_image:
    /* Preserve caller state, then fill every cache line through the return. */
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    move    $t9,$ra
    bgezal  $zero,1f
     nop
1:  addiu   $t0,$ra,.Lhot-1b
    addiu   $t1,$ra,.Lhot_end-1b
    move    $ra,$t9
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    sltu    $t2,$t0,$t1
    bnez    $t2,2b
     nop

    .macro count reg
    mfc0    \reg,$9
    subu    \reg,\reg,$s0
    .endm

    /* Capture the complete public register aperture in registers first. */
    .macro state
    count   $t0
    lw      $t1,0($s2)
    lw      $t2,4($s2)
    lw      $t3,8($s2)
    lw      $t4,12($s2)
    lw      $t5,8($s3)
    count   $t6
    .endm

    .macro keep dest
    sw      $t0,\dest($s1)
    sw      $t6,\dest+4($s1)
    sw      $t1,\dest+8($s1)
    sw      $t2,\dest+12($s1)
    sw      $t3,\dest+16($s1)
    sw      $t4,\dest+20($s1)
    sw      $t5,\dest+24($s1)
    .endm

    .balign 32
.Lhot:
    move    $s1,$a0
    lui     $s2,0xa410
    lui     $s3,0xa430
    lw      $a1,PR_OLD_START($s1)
    lw      $s4,PR_NEXT_START($s1)
    lw      $s5,PR_NEXT_END($s1)
    lw      $s6,PR_MARKER($s1)
    lw      $a2,PR_OLD_END($s1)
    lw      $a3,PR_OLD_GATE($s1)
    lw      $s7,PR_ARM($s1)
    mfc0    $s0,$9
    sw      $s0,PR_EPOCH($s1)
    li      $t8,PR_LIMIT
    beqz    $a1,.Lbefore
     nop
    count   $t0
    sw      $a1,0($s2)
    sync
    sw      $a2,4($s2)
    sync
    count   $t1
    sw      $t0,PR_OLD_WRITE($s1)
    sw      $t1,PR_OLD_WRITE+4($s1)
.Lgate:
    count   $t0
    lw      $t3,8($s2)
    beqz    $s7,.Lparked
     nop
    addiu   $t2,$zero,PR_QUEUED
    bne     $s7,$t2,.Lterminal_gate
     nop
    sltu    $t2,$t3,$a3
    beqz    $t2,.Lbefore
     nop
    b       .Lcheck_gate
     nop
.Lterminal_gate:
    beq     $t3,$a2,.Lbefore
     nop
    b       .Lcheck_gate
     nop
.Lparked:
    lw      $t5,8($s3)
    andi    $t5,$t5,0x20
    beqz    $t5,.Lcheck_gate
     nop
    beq     $t3,$a2,.Lbefore
     nop
.Lcheck_gate:
    sltu    $t2,$t0,$t8
    bnez    $t2,.Lgate
     nop
    b       .Lreturn
     nop

.Lbefore:
    state
    keep    PR_PREDECESSOR
    count   $t0
    ori     $t7,$zero,0x15
    sw      $t7,12($s2)
    ori     $t7,$zero,0x800
    sw      $t7,0($s3)
    sync
    lw      $t2,8($s3)
    count   $t3
    sw      $t0,PR_PREPARE($s1)
    sw      $t3,PR_PREPARE+4($s1)
    sw      $t2,PR_PREPARED_MI($s1)
    /* Status/ACK precede the fresh pair, in the original guest order. */
    count   $t0
    sw      $s4,0($s2)
    sw      $s5,4($s2)
    sync
    count   $t1
    sw      $t0,PR_OFFER($s1)
    sw      $t1,PR_OFFER+4($s1)
    state
    keep    PR_OPENING
    move    $t8,$t0
    li      $t9,PR_LIMIT
    addu    $t8,$t8,$t9

    .macro witness hi
    lw      $t7,\hi($s1)
    bnez    $t7,9f
     nop
    .endm

    /* Keep the first positive and latest negative aperture for each
       public effect. Differences of these brackets need no tie breaking. */
.Lpoll:
    count   $t0
    lw      $t3,8($s2)
    count   $t6
    sltu    $t1,$t3,$s4
    sltu    $t2,$s5,$t3
    or      $t1,$t1,$t2
    witness PR_ADMISSION+4
    bnez    $t1,1f
     nop
    sw      $t6,PR_ADMISSION+4($s1)
    b       9f
     nop
1:  sw      $t0,PR_ADMISSION($s1)
9:
    witness PR_ADVANCE+4
    bnez    $t1,1f
     nop
    beq     $t3,$s4,1f
     nop
    sw      $t6,PR_ADVANCE+4($s1)
    b       9f
     nop
1:  sw      $t0,PR_ADVANCE($s1)
9:
    witness PR_TERMINAL+4
    bne     $t3,$s5,1f
     nop
    sw      $t6,PR_TERMINAL+4($s1)
    b       9f
     nop
1:  sw      $t0,PR_TERMINAL($s1)
9:
    beqz    $s6,.Lirq
     nop
    witness PR_DATA+4
    count   $t0
    lw      $t3,0($s6)
    count   $t6
    li      $t1,PR_INITIAL
    beq     $t3,$t1,1f
     nop
    sw      $t6,PR_DATA+4($s1)
    sw      $t3,PR_MARKER_VALUE($s1)
    b       9f
     nop
1:  sw      $t0,PR_DATA($s1)
9:
.Lirq:
    witness PR_IRQ+4
    count   $t0
    lw      $t3,8($s3)
    count   $t6
    andi    $t3,$t3,0x20
    beqz    $t3,1f
     nop
    sw      $t6,PR_IRQ+4($s1)
    b       9f
     nop
1:  sw      $t0,PR_IRQ($s1)
9:
    lw      $t2,PR_IRQ+4($s1)
    lw      $t3,PR_TERMINAL+4($s1)
    beqz    $t2,1f
     nop
    beqz    $t3,1f
     nop
    beqz    $s6,.Lfinish
     lw     $t4,PR_DATA+4($s1)
    bnez    $t4,.Lfinish
     nop
1:  count   $t0
    sltu    $t2,$t0,$t8
    bnez    $t2,.Lpoll
     nop
.Lfinish:
    state
    keep    PR_SETTLED
.Lreturn:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .balign 32
.Lhot_end:
    .space PRIMER_CODE_BYTES-(.-accu_successor_primer_image)
    .size accu_successor_primer_image,.-accu_successor_primer_image
    .set pop
