#include "rdp_0e_retirement_layout.h"

    .set noreorder
    .set noat
    .set mips3
    .section .rodata.accu64.after_scopes.final.3.rdp_0e_retirement,"a",@progbits
    .balign 32

    .macro wait_clock deadline
1:  mfc0    $t0,$9
    subu    $t1,$t0,\deadline
    bltz    $t1,1b
     nop
    .endm

    .macro read_cut
    wait_clock $s2
    addiu   $s2,$s2,R0E_STEP
    mfc0    $t0,$9
    lw      $t1,0($s5)
    mfc0    $t2,$9
    subu    $t3,$t2,$v0
    bgez    $t3,.Lreturn
     nop
    .endm

    .macro record at, lo, value, hi
    sw      \lo,\at($s0)
    sw      \value,\at+4($s0)
    sw      \hi,\at+8($s0)
    .endm

    .globl accu_rdp_0e_observer, accu_rdp_0e_observer_end
/* a0 points to the fixed cached plan and sample. */
accu_rdp_0e_observer:
    addiu   $sp,$sp,-88
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $fp,64($sp)
    sd      $gp,72($sp)
    sd      $ra,80($sp)
    bal     1f
     move   $s0,$a0
1:  addiu   $t0,$ra,accu_rdp_0e_observer-1b
    addiu   $t1,$t0,accu_rdp_0e_observer_end-accu_rdp_0e_observer
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync

    lw      $s1,0($s0)             /* Count launch deadline */
    lw      $s3,4($s0)             /* exclusive END */
    lw      $s4,8($s0)             /* threshold */
    lw      $s6,12($s0)            /* observer */
    lui     $t9,0xa410
    lui     $t8,0xa430
    lui     $t7,0xa440
    addiu   $s5,$t9,8
    addiu   $v1,$zero,-1
    addiu   $t0,$s6,-R0E_IRQ
    bnez    $t0,3f
     nop
    addiu   $s5,$t8,8
    ori     $v1,$zero,0x20
3:  addiu   $s2,$s1,R0E_STEP
    li      $v0,R0E_LIMIT
    addu    $v0,$v0,$s1
    wait_clock $s1
    mfc0    $t0,$9
    sw      $s3,4($t9)
    sync
    mfc0    $t1,$9
    sw      $t0,R0E_OFFER($s0)
    sw      $t1,R0E_OFFER+4($s0)

    /* This fixed opening snapshot is common to all observers. The
       subsequent polling window keeps its moving records in registers. */
    mfc0    $t0,$9
    lw      $t1,8($t9)
    lw      $t2,0($t9)
    lw      $t3,4($t9)
    lw      $t4,12($t9)
    lw      $t5,8($t8)
    lw      $t6,16($t7)
    mfc0    $t7,$9
    sw      $t0,R0E_ACTIVE($s0)
    sw      $t1,R0E_ACTIVE+4($s0)
    sw      $t2,R0E_ACTIVE+8($s0)
    sw      $t3,R0E_ACTIVE+12($s0)
    sw      $t4,R0E_ACTIVE+16($s0)
    sw      $t5,R0E_ACTIVE+20($s0)
    sw      $t6,R0E_ACTIVE+24($s0)
    sw      $t7,R0E_ACTIVE+28($s0)

    move    $s7,$zero
    move    $fp,$zero
    move    $gp,$zero
.Lreach:
    read_cut
    and     $t3,$t1,$v1
    sltu    $t3,$t3,$s4
    beqz    $t3,.Lenter
     nop
    move    $s7,$t0
    move    $fp,$t1
    b       .Lreach
     move   $gp,$t2

.Lenter:
    move    $a1,$t0
    move    $a2,$t1
    move    $a3,$t2
    move    $t5,$t0
    move    $t6,$t2
    bnez    $s6,.Ldirect
     nop
    beq     $t1,$s3,.Ldirect       /* The fetch skipped straight to END. */
     nop
.Lhold:
    read_cut
    bne     $t1,$a2,.Lchanged
     nop
    move    $t5,$t0
    b       .Lhold
     move   $t6,$t2
.Lchanged:
    record R0E_EXIT, $t0, $t1, $t2
.Ldirect:
    record R0E_BELOW, $s7, $fp, $gp
    record R0E_ENTER, $a1, $a2, $a3
    record R0E_EQUAL, $t5, $a2, $t6
.Lreturn:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $fp,64($sp)
    ld      $gp,72($sp)
    ld      $ra,80($sp)
    jr      $ra
     addiu  $sp,$sp,88
    .balign 32
accu_rdp_0e_observer_end:
