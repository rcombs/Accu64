#include "rdp_overlap_probe.h"

    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.129.rdp_overlap_probe,"a",@progbits
    .balign 32
    .globl accu_rdp_overlap_code,accu_rdp_overlap_end

/* a0: aligned scratch sample, a1: DPC END. Save registers and warm the
 * complete timed path before beam alignment. The only external access
 * from END through the settling wait is the one selected CPU operation. */
accu_rdp_overlap_code:
    addiu   $sp,$sp,-32
    sw      $s0,0($sp)
    sw      $s1,4($sp)
    sw      $s2,8($sp)
    sw      $s3,12($sp)
    sw      $s4,16($sp)
    sw      $s5,20($sp)
    sw      $s6,24($sp)
    sw      $s7,28($sp)
    move    $a2,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,.Lalign-1b
    addiu   $t1,$ra,.Lrestore-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    move    $ra,$a2
    lw      $s0,OVERLAP_PORT($a0)
    lw      $s1,OVERLAP_AGE($a0)
    lw      $s2,OVERLAP_TAG($a0)
    lw      $s3,OVERLAP_OPERATION($a0)
    lw      $t0,OVERLAP_STOP_HI($a0)
    sync

    .balign 32
.Lalign:
    lui     $t0,0xa440
    lui     $t1,0xa470
    lui     $t2,0xa410
    li      $t5,OVERLAP_LINE-2
    li      $t3,OVERLAP_LINE_WAIT
    mfc0    $a3,$9
.Lbeam:
    mfc0    $s4,$9
    lw      $s5,16($t0)
    mfc0    $s6,$9
    andi    $t4,$s5,0x3fe
    beq     $t4,$t5,.Lprior
     subu   $t4,$s6,$a3
    sltu    $t4,$t4,$t3
    bnez    $t4,.Lbeam
     nop
    sw      $zero,0($t0)
    sync
    b       .Lrestore
     move   $v0,$zero
.Lprior:
    li      $t5,OVERLAP_LINE
    move    $t6,$s4
.Ledge_wait:
    mfc0    $s4,$9
    lw      $s5,16($t0)
    mfc0    $s6,$9
    andi    $t4,$s5,0x3fe
    beq     $t4,$t5,.Lstop
     subu   $t4,$s6,$a3
    sltu    $t4,$t4,$t3
    bnez    $t4,.Ledge_wait
     move   $t6,$s4
    sw      $zero,0($t0)
    sync
    b       .Lrestore
     move   $v0,$zero
.Lstop:
    move    $s4,$t6
    sw      $zero,0($t0)
    sync
    mfc0    $a3,$9
    sw      $a3,OVERLAP_STOP_HI($a0)
    addiu   $t0,$s6,OVERLAP_BEAM_HOLD
.Lbeam_hold:
    mfc0    $a3,$9
    subu    $t3,$a3,$t0
    bltz    $t3,.Lbeam_hold
     nop
    lui     $t3,3
    mfc0    $a3,$9
    lw      $t5,16($t1)
    and     $t5,$t5,$t3
    ori     $t0,$zero,OVERLAP_RI_WAIT
    move    $t6,$a3
.Lrefresh:
    mfc0    $t7,$9
    lw      $t8,16($t1)
    mfc0    $t9,$9
    and     $t8,$t8,$t3
    sltu    $v0,$t5,$t8
    bnez    $v0,.Ledge
     subu   $v1,$t9,$a3
    move    $t6,$t7
    sltu    $v0,$v1,$t0
    bnez    $v0,.Lrefresh
     move   $t5,$t8
    b       .Lrestore
     move   $v0,$zero
.Ledge:
    addiu   $t0,$t9,OVERLAP_END_AGE
.Loffer_wait:
    mfc0    $t3,$9
    subu    $v0,$t3,$t0
    bltz    $v0,.Loffer_wait
     nop
    mfc0    $t3,$9
    sw      $a1,4($t2)
    sync
    mfc0    $t4,$9
    addu    $t0,$t4,$s1
.Ltap_wait:
    mfc0    $a2,$9
    subu    $v0,$a2,$t0
    bltz    $v0,.Ltap_wait
     nop
    beqz    $s3,.Lread
     nop
    addiu   $v0,$s3,-OVERLAP_STORE
    mfc0    $a2,$9
    bnez    $v0,.Lafter_store
     nop
    sw      $s2,0($s0)
.Lafter_store:
    sync
    mfc0    $a3,$9
    b       .Lsettle
     move   $s7,$s2
.Lread:
    mfc0    $a2,$9
    lw      $s7,0($s0)
    mfc0    $a3,$9
.Lsettle:
    li      $t0,OVERLAP_DRAIN_AGE
    addu    $t0,$t0,$t4
.Lsettle_wait:
    mfc0    $v0,$9
    subu    $v0,$v0,$t0
    bltz    $v0,.Lsettle_wait
     nop
    sw      $s5,OVERLAP_BEAM($a0)
    sw      $s4,OVERLAP_BEAM_LO($a0)
    sw      $s6,OVERLAP_BEAM_HI($a0)
    sw      $t5,OVERLAP_RI_BEFORE($a0)
    sw      $t8,OVERLAP_RI_EDGE($a0)
    sw      $t6,OVERLAP_RI_LO($a0)
    sw      $t9,OVERLAP_RI_HI($a0)
    sw      $t3,OVERLAP_END_LO($a0)
    sw      $t4,OVERLAP_END_HI($a0)
    sw      $a2,OVERLAP_TAP_LO($a0)
    sw      $a3,OVERLAP_TAP_HI($a0)
    sw      $s7,OVERLAP_VALUE($a0)
    li      $v0,1

    .balign 32
.Lrestore:
    lw      $s0,0($sp)
    lw      $s1,4($sp)
    lw      $s2,8($sp)
    lw      $s3,12($sp)
    lw      $s4,16($sp)
    lw      $s5,20($sp)
    lw      $s6,24($sp)
    lw      $s7,28($sp)
    jr      $ra
     addiu  $sp,$sp,32
    .balign 32
accu_rdp_overlap_end:
