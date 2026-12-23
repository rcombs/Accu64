#include "rdp_paired_plane_probe.h"

    .set noreorder
    .set noat
    .section .rodata.rdp_paired_plane_probe,"a",@progbits
    .balign 32
    .globl accu_paired_plane_code,accu_paired_plane_read,accu_paired_plane_end

/* a0 is an aligned scratch record, a1 is END. The CPU brings the code
 * and scratch lines into cache after the final setup. Sample RI with
 * VI already parked and finish all RI accesses before the END write.
 * Both plane reads execute the same LHU. Everything from END through
 * the settling delay stays in registers except the selected access. */
accu_paired_plane_code:
    move    $a3,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,.Lready-1b
    addiu   $t1,$ra,accu_paired_plane_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    move    $ra,$a3
    lw      $t2,PPL_PORT($a0)
    lw      $t3,PPL_AGE($a0)
    lw      $t4,PPL_HALFWORD($a0)
    lw      $v0,16($a0)
    lw      $v1,32($a0)
    sync

    .balign 32
.Lready:
    lui     $t0,0xa470
    lui     $t1,0xa410
    mfc0    $t5,$9
    lw      $a2,16($t0)
    srl     $t6,$a2,16
    andi    $t6,$t6,3
    move    $t7,$t5
.Lrefresh:
    mfc0    $v0,$9
    lw      $t8,16($t0)
    mfc0    $t9,$9
    srl     $a3,$t8,16
    andi    $a3,$a3,3
    sltu    $v1,$t6,$a3
    bnez    $v1,.Ledge
     subu   $v1,$t9,$t5
    ori     $t6,$zero,PPL_RI_WAIT
    sltu    $v1,$v1,$t6
    beqz    $v1,.Ltimeout
     move   $t6,$a3
    move    $a2,$t8
    b       .Lrefresh
     move   $t7,$v0
.Ledge:
    /* The phase observation requires enabled refresh and a positive
       bank transition. Its record stays in warmed scratch lines. */
    addiu   $v1,$t6,-2
    bnez    $v1,.Ltimeout
     addiu  $t0,$t9,PPL_END_AGE
    sw      $a2,PPL_RI_PRIOR($a0)
    sw      $t8,PPL_RI_EDGE($a0)
    sw      $t7,PPL_RI_LO($a0)
    sw      $t9,PPL_RI_HI($a0)
.Loffer_wait:
    mfc0    $t5,$9
    subu    $v1,$t5,$t0
    bltz    $v1,.Loffer_wait
     nop
    mfc0    $t5,$9
    sw      $a1,4($t1)
    sync
    mfc0    $t6,$9
    addu    $t0,$t6,$t3
.Ltap_wait:
    mfc0    $t7,$9
    subu    $v1,$t7,$t0
    bltz    $v1,.Ltap_wait
     nop
    beqz    $t4,.Lword
     nop
    mfc0    $t7,$9
accu_paired_plane_read:
    lhu     $t8,0($t2)
    mfc0    $t9,$9
    b       .Lsettle
     nop
.Lword:
    mfc0    $t7,$9
    lw      $t8,0($t2)
    mfc0    $t9,$9
.Lsettle:
    ori     $t0,$zero,PPL_SETTLE
    addu    $t0,$t6,$t0
3:  mfc0    $v0,$9
    subu    $v0,$v0,$t0
    bltz    $v0,3b
     nop
    sw      $t5,PPL_END_LO($a0)
    sw      $t6,PPL_END_HI($a0)
    sw      $t7,PPL_TAP_LO($a0)
    sw      $t9,PPL_TAP_HI($a0)
    sw      $t8,PPL_VALUE($a0)
    jr      $ra
     li     $v0,1
.Ltimeout:
    jr      $ra
     move   $v0,$zero
    .balign 32
accu_paired_plane_end:
