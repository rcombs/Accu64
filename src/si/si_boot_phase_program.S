#include "si_boot_phase.h"
#include "si_serial_phase.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.193.si_boot_phase,"a",@progbits
    .balign 32
    .globl sbp_image, sbp_end, sbp_load

sbp_image:
    li      $t0,SIL_RUNNER
    addiu   $t1,$t0,sbp_end-sbp_image
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop

    lui     $a2,0xa480
    lui     $a3,0xa430
    lui     $v0,0xbfc0
    lw      $t7,24($a2)
    lw      $t8,8($a3)
    andi    $t0,$t7,SBP_SI_ACTIVE
    andi    $t1,$t8,SBP_MI_SI
    or      $t0,$t0,$t1
    bnez    $t0,.Lrecord
     move   $t9,$zero
    beqz    $a1,.Lopen
     nop
    b       .Lgate_setup
     nop

    .org sbp_image+SBP_LOAD_OFF-28
.Lopen:
    /* VR4300 UM §§4.6.7 and 6.3.3. No memory or MMIO other
       than the timed LW, and all instructions are prefilled. */
    si_count_taps $t0,$t1,$t2
sbp_load:
    lw      $t3,0x7fc($v0)
    or      $t3,$t3,$zero
    si_count_taps $t4,$t5,$t6
    lw      $v0,24($a2)
    lw      $v1,8($a3)
    sw      $t0,SBP_OPEN($a0)
    sw      $t1,SBP_OPEN+4($a0)
    sw      $t2,SBP_OPEN+8($a0)
    sw      $t4,SBP_CLOSE($a0)
    sw      $t5,SBP_CLOSE+4($a0)
    sw      $t6,SBP_CLOSE+8($a0)
    sw      $t3,SBP_VALUE($a0)
    sw      $v0,SBP_AFTER_SI($a0)
    sw      $v1,SBP_AFTER_MI($a0)
    ori     $t9,$zero,1
.Lrecord:
    sw      $t7,SBP_BEFORE_SI($a0)
    sw      $t8,SBP_BEFORE_MI($a0)
    jr      $ra
     sw     $t9,SBP_DONE($a0)

.Lgate_setup:
    /* Three instructions back to .Lopen and six clocks to its last
       MFC0. The gate argument is the desired last tap in CPU clocks. */
    addiu   $a1,$a1,-9
    srl     $v0,$a1,1
    andi    $v1,$a1,1
    move    $t3,$ra
    bal     .Lgate
     nop
    move    $ra,$t3
    b       .Lopen
     lui    $v0,0xbfc0
.Lmissed_gate:
    b       .Lrecord
     move   $ra,$t3
.Lgate:
    si_gate_count .Lmissed_gate

    .balign 32
sbp_end:

    .section .accu64_cold_scope.text,"ax",@progbits
    .balign 32
    .globl sbp_entry_sample
    .type sbp_entry_sample,@function
    .ent sbp_entry_sample
sbp_entry_sample:
    /* At ELF entry IPL3 has drained and acknowledged SI. Warm both
       arms through their branch and delay slot, plus the common finish.
       A refill past the last tap can stall its execution. There are no
       device writes. All accesses before the closing taps are uncached SI/MI
       reads outside the bracket and the selected PIF load inside it. */
    la      $t2,.Lentry_read
    la      $t3,.Lentry_control
    cache   0x14,0($t2)
    cache   0x14,32($t2)
    cache   0x14,64($t2)
    cache   0x14,0($t3)
    cache   0x14,32($t3)
    cache   0x14,64($t3)
    la      $t0,.Lentry_finish
    cache   0x14,0($t0)
    bnez    $a1,.Lentry_guard
     lui    $a2,0xa480
    move    $t2,$t3
.Lentry_guard:
    lui     $a3,0xa430
    lw      $t7,24($a2)
    lw      $t8,8($a3)
    andi    $t0,$t7,SBP_SI_ACTIVE
    andi    $t1,$t8,SBP_MI_SI
    or      $t0,$t0,$t1
    bnez    $t0,.Lentry_record
     move   $t9,$zero
    jr      $t2
     lui    $v0,0xbfc0

    /* In both arms two instructions separate the last opening tap
       from the first closing tap. The OR witnesses the load result.
       VR4300 UM §§4.6.7 and 6.3.3. */
    .macro sbp_entry_arm read
    si_count_taps $t0,$t1,$t2
    .if \read
        lw  $t3,0x7fc($v0)
    .else
        move $t3,$zero
    .endif
    or      $t3,$t3,$zero
    si_count_taps $t4,$t5,$t6
    b       .Lentry_finish
     nop
    .endm

    .balign 32
.Lentry_read:
    sbp_entry_arm 1
    .balign 32
.Lentry_control:
    sbp_entry_arm 0

.Lentry_finish:
    lw      $v0,24($a2)
    lw      $v1,8($a3)
    si_save_count SBP_OPEN,$t0,$t1,$t2
    si_save_count SBP_CLOSE,$t4,$t5,$t6
    sw      $t3,SBP_VALUE($a0)
    sw      $v0,SBP_AFTER_SI($a0)
    sw      $v1,SBP_AFTER_MI($a0)
    ori     $t9,$zero,1
.Lentry_record:
    sw      $t7,SBP_BEFORE_SI($a0)
    sw      $t8,SBP_BEFORE_MI($a0)
    jr      $ra
     sw     $t9,SBP_DONE($a0)
    .end sbp_entry_sample
    .set pop
