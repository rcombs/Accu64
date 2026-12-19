#include "rdp_idle_pairs_layout.h"
#include "count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.dpc_idle_pairs_image,"a",@progbits
    .balign 32
    .globl drp_image,drp_body,drp_end

    .macro drp_tags offset
    li      $t0,DRP_CODE+DRP_OPEN
    addiu   $t1,$t0,32*DRP_LINES
    addiu   $t2,$s0,\offset
1:  cache   0x04,0($t0)
    addiu   $t0,$t0,32
    addiu   $t2,$t2,4
    mfc0    $t3,$28
    nop
    bne     $t0,$t1,1b
     sw     $t3,-4($t2)
    .endm

drp_image:
    addiu   $sp,$sp,-48
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    move    $s0,$a2
    mfc0    $s4,$28
    mfc0    $s5,$29
    li      $t0,DRP_CODE
    addiu   $t1,$t0,DRP_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    drp_tags DRP_IPRE

    lw      $s3,DRP_END($s0)
    lui     $t0,0xa410
    lui     $t9,DRP_CODE>>16
    ori     $t9,$t9,(DRP_CODE & 0xffff)+(.Lrunway-drp_image)+20
    b       .Lprepare
     ori    $v0,$zero,0x1234
    nop
.Loffer:
    sync
    mfc0    $s1,$9
    bnezl   $s3,2f
     sw     $s3,4($t0)
2:  sync
    mfc0    $s2,$9
.Lgate:
    accu_count_phase_jump

.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lopen
     nop

    .org drp_image+DRP_OPEN
.Lopen:
    /* VR4300 User's Manual §§4.6.5 and 6.3.3: retain the load-use
       interlock and recover both halves of the half-rate Count. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
drp_body:
    nop                         /* First LW or empty. */
    nop                         /* Adjacent LW, early dependency, or spacer. */
    nop                         /* Spaced LW or empty. */
    or      $t6,$v0,$zero
    or      $t7,$v1,$zero
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9

    sw      $t0,DRP_STAMP($s0)
    sw      $t1,DRP_STAMP+4($s0)
    sw      $t2,DRP_STAMP+8($s0)
    sw      $t3,DRP_STAMP+12($s0)
    sw      $t4,DRP_STAMP+16($s0)
    sw      $t5,DRP_STAMP+20($s0)
    sw      $s1,DRP_OFFER($s0)
    sw      $s2,DRP_OFFER+4($s0)
    sw      $v0,DRP_VALUE($s0)
    sw      $v1,DRP_VALUE+4($s0)
    sw      $t6,DRP_USED($s0)
    sw      $t7,DRP_USED+4($s0)
    sw      $t8,DRP_USED+8($s0)
    drp_tags DRP_IPOST
    mtc0    $s4,$28
    mtc0    $s5,$29
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    jr      $ra
     addiu  $sp,$sp,48

.Lprepare:
    /* Anchor the idle dwell to one observed refresh-bank edge. DP is
       drained here. The active END-relative path never observes RI. */
    ori     $v1,$zero,0x5678
    move    $t8,$zero
    lw      $t1,DRP_SETTLE($s0)
    beqz    $t1,.Loffer
     sync
    lui     $t7,0xa470
    lui     $t3,1
    mfc0    $t6,$9
    lw      $t2,0x10($t7)
    and     $t2,$t2,$t3
    move    $s1,$t6
3:  mfc0    $t5,$9
    lw      $t4,0x10($t7)
    mfc0    $s2,$9
    and     $t4,$t4,$t3
    bne     $t4,$t2,4f
     subu   $t4,$s2,$t6
    sltiu   $t4,$t4,16384
    bnez    $t4,3b
     move   $s1,$t5
    b       .Lgate
     move   $s2,$zero
4:  mfc0    $t5,$9
    nop
    subu    $t5,$t5,$s2
    sltu    $t5,$t5,$t1
    bnez    $t5,4b
     nop
    b       .Lgate
     nop
    .org drp_image+DRP_CODE_BYTES
drp_end:
    .set pop
