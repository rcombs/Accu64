#include "sp_waiting_store_turn_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.162.sp_waiting_store,"a",@progbits
    .balign 32
    .globl accu_swt_image, accu_swt_end, accu_swt_release, accu_swt_first, accu_swt_second
accu_swt_image:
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
    move    $t6,$a1                 /* Requested active halfline. */
    lw      $s1,SWT_PLAN+0($s0)     /* First SW, cached or KSEG1. */
    lw      $s2,SWT_PLAN+4($s0)     /* Second SW, resident or KSEG1. */
    lw      $s3,SWT_PLAN+8($s0)     /* First ordered backing read. */
    lw      $s4,SWT_PLAN+12($s0)    /* Same backing address as the second SW. */
    lw      $s5,SWT_PLAN+16($s0)    /* Requested Count age. */
    lw      $s6,SWT_PLAN+20($s0)    /* Line to leave at the first SW index. */
    lw      $s7,SWT_PLAN+24($s0)    /* SP_STATUS command. */
    lw      $fp,SWT_PLAN+28($s0)    /* Make the initial line dirty. */
    bal     .Lpc
     nop
.Lpc:
    addiu   $t0,$ra,accu_swt_image-.Lpc
    addiu   $t1,$t0,accu_swt_end-accu_swt_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    /* Final D-cache preparation is after all stack and plan loads.
       The primary and second store indices are distinct. */
    lui     $v0,(SWT_DIRTY_VALUE >> 16)
    ori     $v0,$v0,(SWT_DIRTY_VALUE & 0xffff)
    lui     $t1,0xdfff
    ori     $t1,$t1,0xffff
    and     $t0,$s2,$t1            /* Cached alias of the second line. */
    lw      $t1,0($t0)
    beqz    $fp,2f
     lw     $t1,0($s6)
    sw      $v0,0($s6)
2:  sync

    /* Take the first observed target halfline after its predecessor. The parked arm
       writes SET_HALT through the same SP_STATUS issue site. */
    lui     $a1,0xa440
    lui     $a2,0xa404
    mfc0    $t1,$9
    lui     $t2,0x20
    addu    $t1,$t1,$t2
    addiu   $t3,$t6,-2
3:  lw      $v0,16($a1)
    mfc0    $t0,$9
    andi    $t4,$v0,0x3fe
    subu    $t0,$t0,$t1
    bgez    $t0,.Ltimeout
     nop
    bne     $t4,$t3,3b
     nop
4:  lw      $v0,16($a1)
    mfc0    $t0,$9
    andi    $t4,$v0,0x3fe
    subu    $t0,$t0,$t1
    bgez    $t0,.Ltimeout
     nop
    beq     $t4,$t3,4b
     subu   $t5,$t4,$t6
    bnez    $t5,.Ltimeout
     move   $a1,$v0

    mfc0    $a3,$9
accu_swt_release:
    sw      $s7,16($a2)
    sync
    mfc0    $v1,$9

    .macro swt_gate target
1:  mfc0    $t0,$9
    nop
    subu    $t0,$t0,\target
    bltz    $t0,1b
     nop
    .endm

    /* Read the opening cursor ahead of the issue gate. MMIO is outside
       the store/drain interval in every mode. */
    addu    $t1,$a3,$s5
    addiu   $t9,$t1,-SWT_BEFORE_LEAD
    swt_gate $t9
    mfc0    $t2,$9
    lw      $a0,16($a2)
    lw      $t3,4($a2)
    mfc0    $t4,$9
    lui     $v0,(SWT_STORE_VALUE >> 16)
    ori     $v0,$v0,(SWT_STORE_VALUE & 0xffff)
    lui     $fp,(SWT_PAIR_VALUE >> 16)
    ori     $fp,$fp,(SWT_PAIR_VALUE & 0xffff)
    swt_gate $t1

    /* VR4300 UM 12.5.3 and 12.5.4 distinguish a store refill with a
       dirty victim from an uncached posted word. Mark retirement as
       seen by Count, then force ordering after a fixed register-only
       delay. Consume each load before taking its closing stamp. */
    mfc0    $t5,$9
accu_swt_first:
    sw      $v0,0($s1)
    mfc0    $t6,$9
accu_swt_second:
    sw      $fp,0($s2)
    mfc0    $t7,$9
    nop
    addiu   $t1,$t7,SWT_DRAIN_GAP
    swt_gate $t1
    mfc0    $t8,$9
    sync
    mfc0    $t9,$9
    lw      $v0,0($s3)
    or      $fp,$v0,$zero
    mfc0    $s6,$9
    lw      $v0,0($s4)
    or      $s7,$v0,$zero
    mfc0    $s5,$9

    mfc0    $s1,$9
    lw      $s2,4($a2)
    lw      $s3,16($a2)
    mfc0    $s4,$9
    nop

    /* Publish only after the last observation. */
    sw      $a1,SWT_BEAM($s0)
    sw      $a3,SWT_RELEASE_LO($s0)
    sw      $v1,SWT_RELEASE_HI($s0)
    sw      $t2,SWT_BEFORE+0($s0)
    sw      $t3,SWT_BEFORE+4($s0)
    sw      $a0,SWT_BEFORE+8($s0)
    sw      $t4,SWT_BEFORE+12($s0)
    sw      $t5,SWT_FIRST_LO($s0)
    sw      $t6,SWT_FIRST_HI($s0)
    sw      $t7,SWT_SECOND_HI($s0)
    sw      $t8,SWT_SYNC_LO($s0)
    sw      $t9,SWT_SYNC_HI($s0)
    sw      $s6,SWT_ORDERED($s0)
    sw      $fp,SWT_FIRST_WORD($s0)
    sw      $s5,SWT_DEPENDENT($s0)
    sw      $s7,SWT_SECOND_WORD($s0)
    sw      $s1,SWT_AFTER+0($s0)
    sw      $s2,SWT_AFTER+4($s0)
    sw      $s3,SWT_AFTER+8($s0)
    sw      $s4,SWT_AFTER+12($s0)
    b       .Lreturn
     ori    $v0,$zero,1
.Ltimeout:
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
    ld      $s7,64($sp)
    ld      $fp,72($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32
accu_swt_end:
    .set pop
