#include "reset_timing_layout.h"
#include "reset_divider_layout.h"
#include "reset_warm_dma_layout.h"
#include "../cpu/count_phase_gate.inc"

    .set noreorder
    .set noat
    .section .rodata.reset_divider,"a",@progbits
    .balign 32
    .globl rvd_exception, rvd_visit, rvd_end, rvd_jump
    .globl rvd_first_cut, rvd_first_close, rvf_delay, rvf_save
    .globl rvq_initial, rvq_begin, rvq_save

    .macro rvd_regs op
    lui     $k0,RVD_SAVE>>16
    .set rvd_offset,(RVD_SAVE&0xffff)
    .irp reg,v0,v1,a0,a1,a2,a3,t0,t1,t2,t3,t4,t5,t6,t7,t8,t9,ra
    \op     $\reg,rvd_offset($k0)
    .set rvd_offset,rvd_offset+8
    .endr
    .endm

    .macro rvd_taps first,middle,last
    mfc0    \first,$9
    nop
    nop
    mfc0    \middle,$9
    nop
    nop
    mfc0    \last,$9
    .endm

    .macro rvd_exception_body visit
    /* The original handler has already stamped the vector, preserved
       Count and ErrorEPC, recorded the tags and disarmed WatchLo. */
    lui     $k0,RIT_EARLY_RECORD>>16
    lw      $k1,(RIT_EARLY_RECORD&0xffff)+8($k0)
    li      $k0,RIT_SP_WATCH_EPC
    bne     $k1,$k0,.Lresume\@
     lui    $k0,RIT_EARLY_RECORD>>16
    lw      $k1,(RIT_EARLY_RECORD&0xffff)+4($k0)
    lui     $k0,0x8000
    ori     $k0,$k0,0x7c
    and     $k1,$k1,$k0
    xori    $k1,$k1,0x5c
    bnez    $k1,.Lresume\@
     nop
    rvd_regs sd
    li      $a0,RVD_EARLY
    lw      $a1,(RVD_ORDER&0xffff)($k0)
    bal     \visit
     nop
    rvd_regs ld
    sync
.Lresume\@:
    eret
     nop
    .endm

rvd_exception:
    rvd_exception_body rvd_visit

    /* The pre-PRE-NMI visitor calls this same copied routine with
       the same non-command PIF RAM word. The returned data stays
       in a temporary register and is never saved. */
    .balign 32
rvd_visit:
    li      $t0,RVD_CODE
    addiu   $t1,$t0,RVD_CODE_BYTES
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop
    lui     $t0,0xa480
    lui     $t1,0xa430
    lw      $t2,24($t0)
    lw      $t3,8($t1)
    mfc0    $t4,$9
    sw      $t2,RVD_PRE_SI($a0)
    sw      $t3,RVD_PRE_MI($a0)
    andi    $t2,$t2,3
    bnez    $t2,.Lexit
     sw     $t4,RVD_QUIET_START($a0)

    li      $v1,RVD_PIF_DATA
    addiu   $t8,$a0,RVD_CUTS
    move    $v0,$zero
    sll     $a1,$a1,1
rvq_initial:
    ori     $t0,$zero,1
    subu    $a1,$t0,$a1

.Lsettle:
    mfc0    $t0,$9
    nop
    nop
    addiu   $t0,$t0,RVD_QUIET
.Lhold:
    mfc0    $t1,$9
    nop
    nop
    subu    $t1,$t1,$t0
    bltz    $t1,.Lhold
     nop
rvd_first_cut:
    beqz    $v0,.Lopen
     nop

    /* Use the shared six-clock gate. The initial close supplies
       the epoch. The measured triplet verifies every realized phase. */
    lui     $t9,RVD_CODE>>16
    ori     $t9,$t9,(RVD_CODE&0xffff)+(.Lgate-rvd_exception)
    accu_count_phase_jump $a2
    .rept 5
    nop
    .endr
.Lgate:
    b       .Lopen
     nop
.Lopen:
    /* Include the two final slots between the runway branch and the
       opening triplet. Both the ungated anchor and the sweep enter here. */
    nop
    nop
    rvd_taps $t0,$t1,$t2
    nop
    nop
    lw      $t3,0($v1)
    or      $t3,$t3,$zero
    rvd_taps $t4,$t5,$t6

    sw      $t0,0($t8)
    sw      $t1,4($t8)
    sw      $t2,8($t8)
    sw      $t4,12($t8)
    sw      $t5,16($t8)
    sw      $t6,20($t8)
    bnez    $v0,.Ladvance
     addiu  $t8,$t8,RVD_CUT_BYTES
rvd_first_close:
    move    $a2,$t4
    bgtz    $a1,.Lnext
     move   $a3,$zero
    ori     $a3,$zero,RVD_PHASES-1
    b       .Lnext
     nop
.Ladvance:
    addu    $a3,$a3,$a1
.Lnext:
    addiu   $v0,$v0,1
    sltiu   $t0,$v0,RVD_READS
    bnez    $t0,.Lsettle
     nop

    lui     $t0,0xa480
    lui     $t1,0xa430
    lw      $t2,24($t0)
    lw      $t3,8($t1)
    nop
    sw      $t2,RVD_POST_SI($a0)
    sw      $t3,RVD_POST_MI($a0)
    sync
    sw      $v0,RVD_DONE($a0)
.Lexit:
    jr      $ra
     nop

    /* Selected only after the pre-PRE-NMI control has returned. Every
       delay uses the same cached two-slot loop and the same PIF LW PC.
       VR4300 UM §§4.2 and 6.3.3 describe the delay slot and Count.
       The first opening tap is RVF_RUNWAY + 2 * a2 clocks from this tap. */
    .balign 32
rvf_delay:
    lui     $a2,RVF_DELAY>>16
    lw      $a2,(RVF_DELAY&0xffff)($a2)
    rvd_taps $k0,$k1,$t7
.Ldelay:
    bnez    $a2,.Ldelay
     addiu  $a2,$a2,-1
    b       .Lopen
     nop

    .macro rvd_save_runway
    sw      $k0,RVF_TAPS($a0)
    sw      $k1,RVF_TAPS+4($a0)
    sw      $t7,RVF_TAPS+8($a0)
    .endm

rvf_save:
    rvd_save_runway
    b       .Lnext
     move   $a3,$zero

    /* Both visits select their first address and Count wait before the
       fixed opening. Keep the original LW/consumer at .Lopen in use. */
rvq_begin:
    lui     $a2,RVQ_GAP>>16
    lw      $v1,(RVQ_TARGET&0xffff)($a2)
    lw      $a2,(RVQ_GAP&0xffff)($a2)
    ori     $a1,$zero,1
    mfc0    $t0,$9
    nop
    nop
    b       .Lhold
     addu   $t0,$t0,$a2

    /* Restore the RAM target after the first close. The second read can
       still reach the warm edge after a fast predecessor. Later reads
       follow the original settled gap and six-phase gate. */
rvq_save:
    rvd_save_runway
    sw      $v1,RVQ_ADDRESS($a0)
    li      $v1,RVD_PIF_DATA
    ori     $v0,$zero,1
    move    $a3,$zero
    mfc0    $t0,$9
    nop
    nop
    b       .Lhold
     addiu  $t0,$t0,RVQ_NEXT
rvd_end:

rvd_jump:
    j       RVD_CODE
     nop

#include "reset_warm_dma_program.inc"
