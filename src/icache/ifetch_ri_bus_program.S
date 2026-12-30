#include "ifetch_ri_bus_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.ifetch_ri_bus,"a",@progbits
    .balign 32
    .globl rbs_hook, rbs_pi_store, rbs_to_gate, rbs_commit, rbs_to_restore
    .globl rbs_wait, rbs_to_spill
rbs_hook:
    lw      $t1,RBS_LEAD($s0)
    lw      $t2,RBS_TAP_AGE($s0)
    lw      $a0,RBS_TAP_ADDR($s0)
    lw      $t3,RBS_LENGTH($s0)
    subu    $t1,$s3,$t1
    addu    $s2,$s3,$t2
    li      $t0,SCR_PRIME | 0x20000000
    lw      $s6,0($t0)
    or      $s6,$s6,$zero
    lui     $t4,0xa460
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t1
    bltz    $t0,1b
     nop
    mfc0    $k0,$9
rbs_pi_store:
    sw      $t3,12($t4)
    mfc0    $k1,$9
rbs_to_gate:
    nop
     nop
rbs_commit:
    sw      $k0,RBS_OFFER($s0)
    sw      $k1,RBS_OFFER_CLOSE($s0)
    sw      $a0,RBS_SAMPLE($s0)
    ori     $t1,$zero,1
    sw      $t1,SCR_DONE($s0)
rbs_to_restore:
    nop
     nop
rbs_wait:
    /* The timed triplet is complete. Allow normal PI settlement
       without polling the active transfer or spilling into DRAM. */
    addiu   $t2,$k1,1500
2:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,2b
     nop
    sw      $t3,SCR_OPEN($s0)
    sw      $t4,SCR_OPEN+4($s0)
rbs_to_spill:
    nop
     nop
    .org rbs_hook+RBS_HOOK_BYTES

    .globl rbs_observer, rbs_zero_t1
rbs_observer:
    mfc0    $v1,$9
    /* Keep the last fill, prior RAM read and PI launch outside the
       isolated observation. Only the single dependent LW touches
       the bus here. VR4300 User's Manual §§4.6.5, 6.3.3 and 12.5.4. */
1:  mfc0    $t0,$9
    subu    $t0,$t0,$s2
    bltz    $t0,1b
     nop
    mfc0    $t9,$9
    lw      $a0,0($a0)
    or      $a0,$a0,$zero
    nop
    nop
    nop
    nop
    mfc0    $a2,$9
    mfc0    $a3,$9
    mfc0    $v0,$9
    jr      $ra
     ori    $a1,$zero,SCR_TAG
    .org rbs_observer+SCR_BODY_BYTES
rbs_zero_t1:
    move    $t1,$zero
    .set pop
