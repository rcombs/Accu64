#include "si_serial_refill.h"
#include "si_serial_poll_turn.h"
#include "si_sample_aperture.h"
#include "si_sample_late_layout.h"
#include "si_posted_dpc_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"
#include "rdram/ri_collision_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.si_serial_poll_turn_image,"a",@progbits
    .balign 32
    .globl spt_image, spt_end, spt_store, spt_idle, spt_independent, spt_adjacent, spt_separated
    .globl spt_poll_body, spt_poll_end
    .globl spt_store_publish, ssa_tail, ssa_end, ssa_body, ssa_body_end
    .globl spt_offer_gate, ssa_trace, ssl_offer, ssl_after_store, ssl_after_read, ssl_end
    .globl sdt_reader_setup, sdt_tail, sdt_end, sdt_head, sdt_probe, sdt_probe_end, sdt_ops

    .macro spt_taps first,middle,last
    mfc0    \first,$9
    nop
    nop
    mfc0    \middle,$9
    nop
    nop
    mfc0    \last,$9
    .endm

    .macro spt_record offset,first,middle,last
    sw      \first,\offset($a0)
    sw      \middle,\offset+4($a0)
    sw      \last,\offset+8($a0)
    .endm

    .macro spt_wait goal,temp
1:  mfc0    \temp,$9
    subu    \temp,\temp,\goal
    bltz    \temp,1b
     nop
    .endm

/* The installed caller uses SFE1's frame and whole-image warming.
 * Argument a1 selects the CPU opening and the store/guard history.
 * All trace and stack writes leave the timed SP body untouched. */
spt_image:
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
    lw      $s1,SPT_ORIGIN($a0)
sdt_reader_setup:
    lui     $s2,0xa480
    li      $s3,0xbfc007c0
    move    $s4,$a1
    lw      $s6,SPT_PAYLOAD($a0)
    lw      $s7,SPT_PC($a0)
    li      $t0,SSF_CODE
    addiu   $t1,$t0,SSF_OVERLAP_CODE_BYTES
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop
    sync
    andi    $t0,$s4,SPT_LOOP
    beqz    $t0,.Lfirst_edge
     nop
    /* Start both guard visits with the same idle dwell. */
    mfc0    $t0,$9
    addiu   $t0,$t0,8192
    spt_wait $t0,$t1
.Lfirst_edge:
    sru_refresh_poll
    beqz    $v1,.Lreturn
     addiu  $t0,$t7,192
    sw      $v0,SPT_EDGE($a0)
    sw      $t7,SPT_EDGE+4($a0)
    ori     $t2,$zero,1
    sw      $t2,SPT_EDGE_SEEN($a0)
    lw      $t1,16($t9)
    sw      $t1,SPT_RI($a0)
    spt_wait $t0,$t1
    andi    $t0,$s4,SPT_LOOP
    beqz    $t0,.Loffer
     nop

    /* The same settled guard LW anchors the 48-Count serial phase
       in both histories (PWC1 and VR4300 UM §6.3.3). The long
       history checks the RI opportunity two line periods later. */
    lw      $t3,4($s3)
    or      $t3,$t3,$zero
    spt_taps $t4,$t5,$t6
    spt_record SPT_GUARD,$t4,$t5,$t6
    sw      $t3,SPT_GUARD_VALUE($a0)
    move    $fp,$t4
    subu    $s0,$t5,$t4
    addiu   $s0,$s0,-1
    andi    $t0,$s4,SPT_RECENT
    bnez    $t0,.Ltarget
     addiu  $v0,$fp,SPT_RECENT_AGE
    /* The visible BANK bit can miss the projected transition.
       Look for either polarity around the projected opportunity,
       then leave the exact PIF-relative offer gate in charge. */
    lw      $t6,SPT_EDGE+4($a0)
    addiu   $t6,$t6,2*RCS_PERIOD
    addiu   $t0,$t6,-128
    spt_wait $t0,$t1
    lui     $t9,0xa470
    mfc0    $t0,$9
    lw      $t2,16($t9)
    addiu   $t6,$t6,128
.Lquiet_edge:
    mfc0    $t3,$9
    lw      $t1,16($t9)
    mfc0    $t7,$9
    xor     $t4,$t2,$t1
    sll     $t4,$t4,15
    bltz    $t4,.Lquiet_seen
     subu   $t4,$t7,$t6
    bltz    $t4,.Lquiet_edge
     move   $t0,$t3
    sw      $zero,SPT_EDGE_SEEN($a0)
    b       .Lquiet_ready
     nop
.Lquiet_seen:
    sw      $t0,SPT_EDGE($a0)
    sw      $t7,SPT_EDGE+4($a0)
.Lquiet_ready:
    sw      $t1,SPT_RI($a0)
    addiu   $v0,$fp,SPT_QUIET_AGE
.Ltarget:
spt_offer_gate:
    bal     .Lhalf_gate
     move   $v1,$s0

.Loffer:
    spt_taps $s5,$t1,$t2
spt_store:
    sw      $s6,0($s3)
    mfc0    $t3,$9
spt_store_publish:
    spt_record SPT_OFFER,$s5,$t1,$t2
    sw      $t3,SPT_STORE_CLOSE($a0)
    addiu   $t0,$s5,160
    andi    $t1,$s4,SPT_RECENT
    beqz    $t1,.Lpre_wait
     nop
    andi    $t1,$s4,SPT_EARLY
    bnez    $t1,.Lpre_wait
     addiu  $t0,$t0,-24
    addiu   $t0,$t0,72
.Lpre_wait:
    spt_wait $t0,$t1
    mfc0    $t0,$9
    lw      $t1,24($s2)
    mfc0    $t2,$9
    spt_record SPT_PRE,$t0,$t1,$t2
    andi    $a3,$s4,7
    move    $v0,$zero
    move    $v1,$zero
    move    $at,$zero
    move    $a2,$zero
    li      $t9,SSF_CODE
    addiu   $t9,$t9,.Lrunway-spt_image+20
    accu_count_phase_jump $s1
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lopen
     nop
.Lopen:
    mfc0    $k0,$9
    nop
    nop
    mfc0    $k1,$9
    nop
    nop
    nop
    nop
    mfc0    $t3,$9
    jalr    $s7
     nop
    spt_taps $t4,$t5,$t6
    mfc0    $t7,$9
    lw      $t8,24($s2)
    mfc0    $t9,$9
    lui     $fp,0xa430
    mfc0    $s3,$9
    lw      $s6,8($fp)
    mfc0    $s7,$9
    /* Sample BANK after the timed interval and MI.SI bracket, before
       writing the trace can carry the read into the next refresh slot. */
    lui     $s2,0xa470
    lw      $s5,16($s2)

    spt_record SPT_STAMPS,$k0,$k1,$t3
    spt_record SPT_STAMPS+12,$t4,$t5,$t6
    spt_record SPT_POST,$t7,$t8,$t9
    spt_record SPT_MI,$s3,$s6,$s7
    spt_record SPT_VALUES,$v1,$a2,$a3
    sw      $at,SPT_VALUES+12($a0)
    spt_record SPT_POLL_STAMPS,$t0,$t1,$t2
    sw      $v0,SPT_RETURNED($a0)
    sw      $s5,SPT_RI+4($a0)
    ori     $t0,$zero,1
    sw      $t0,SPT_DONE($a0)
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

/* Same two-clock gate as PWC1. */
.Lhalf_gate:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    subu    $t1,$t1,$t0
    addiu   $t1,$t1,-1
    subu    $t0,$v0,$t0
    sll     $t0,$t0,1
    addu    $t0,$t0,$v1
    subu    $t0,$t0,$t1
    addiu   $t0,$t0,-21
    bltz    $t0,.Lreturn
     andi   $t1,$t0,1
    srl     $t0,$t0,1
    beqz    $t1,1f
     nop
    nop
1:  bnez    $t0,1b
     addiu  $t0,$t0,-1
    jr      $ra
     nop
    .balign 32
spt_end:

/* The aperture copy branches here in place of the first two post-SW
   trace stores. Through the SW it executes the original SPT1 worker,
   including the guard-relative store phase and RI observation. */
ssa_tail:
    move    $fp,$t3
    move    $s0,$t1
    move    $s6,$t2
    srl     $t4,$s4,SSA_GATE_SHIFT
    subu    $v1,$s0,$s5
    addiu   $v1,$v1,-1
    addu    $t4,$t4,$v1
    srl     $v0,$t4,1
    addu    $v0,$v0,$s5
    andi    $t0,$s4,SSA_MI
    beqz    $t0,.Lssa_gate
     ori    $s2,$s2,24
    lui     $s2,0xa430
    ori     $s2,$s2,8
.Lssa_gate:
    bal     .Lhalf_gate
     andi   $v1,$t4,1

    /* Use the same 3/5 pre-call and 3/3 post-call taps as SPT1.
       No memory operation follows the offer before the single LW. */
    mfc0    $k0,$9
    nop
    nop
    mfc0    $k1,$9
    nop
    nop
    nop
    nop
    mfc0    $t3,$9
    jalr    $s7
     nop
    spt_taps $t4,$t5,$t6
ssa_trace:
    lui     $t9,0xa470
    lw      $s3,16($t9)
.Lssa_spill:
    spt_record SPT_OFFER,$s5,$s0,$s6
    sw      $fp,SPT_STORE_CLOSE($a0)
    spt_record SPT_STAMPS,$k0,$k1,$t3
    spt_record SPT_STAMPS+12,$t4,$t5,$t6
    sw      $t0,SPT_POLL_STAMPS($a0)
    sw      $t1,SPT_POLL_STAMPS+4($a0)
    sw      $v1,SPT_VALUES($a0)
    sw      $a2,SPT_VALUES+4($a0)
    sw      $s3,SPT_RI+4($a0)
    ori     $t0,$zero,1
    b       .Lreturn
     sw     $t0,SPT_DONE($a0)
    .balign 32
ssa_end:

/* The #559 copy takes this path after its aligned caller NOP. The
   actual word store and the successor run at the same worker PCs
   in a visit. Keep all cuts in registers until the warm return. */
sdt_tail:
    move    $a1,$s6
    move    $s0,$t1
    move    $s6,$t2
    move    $a2,$s1
    lui     $s1,0xa400
    andi    $a3,$s4,7
    li      $t9,SSF_CODE
    addiu   $t9,$t9,.Lsdt_runway-spt_image+20
    accu_count_phase_jump $a2
.Lsdt_runway:
    .rept 5
    nop
    .endr
    b       .Lsdt_open
     nop
.Lsdt_open:
    mfc0    $k0,$9
    srl     $a3,$s4,SDT_LOOP_SHIFT
    nop
    mfc0    $k1,$9
    nop
    nop
    nop
    nop
    mfc0    $t3,$9
    jalr    $s7
     nop
    spt_taps $t4,$t5,$t6
    lui     $t9,0xa480
    mfc0    $t7,$9
    lw      $t8,24($t9)
    mfc0    $t9,$9
    lui     $s1,0xa430
    mfc0    $s2,$9
    lw      $s3,8($s1)
    mfc0    $s1,$9
    lui     $s4,0xa470
    lw      $s4,16($s4)
    spt_record SPT_STAMPS,$k0,$k1,$t3
    spt_record SPT_STAMPS+12,$t4,$t5,$t6
    spt_record SPT_POST,$t7,$t8,$t9
    spt_record SPT_MI,$s2,$s3,$s1
    spt_record SPT_OFFER,$s5,$s0,$s6
    sw      $v0,SPT_VALUES+8($a0)
    sw      $at,SPT_STORE_CLOSE($a0)
    sw      $v1,SPT_VALUES($a0)
    sw      $a2,SPT_VALUES+4($a0)
    spt_record SPT_POLL_STAMPS,$t0,$t1,$t2
    sw      $s4,SPT_RI+4($a0)
    ori     $t0,$zero,1
    b       .Lreturn
     sw     $t0,SPT_DONE($a0)
    .balign 32
sdt_end:

/* The late-sample scope changes only the original gate branch and
   the two branches out of the SSA1 store and return paths. */
ssl_offer:
    srl     $t0,$s4,SSL_PHASE_SHIFT
    andi    $t0,$t0,SSL_PHASE_MASK
    addu    $t0,$t0,$s0
    srl     $t1,$t0,1
    addu    $v0,$v0,$t1
    lui     $ra,SSF_CODE>>16
    ori     $ra,$ra,(SSF_CODE & 0xffff)+(.Loffer-spt_image)
    b       .Lhalf_gate
     andi   $v1,$t0,1

ssl_after_store:
    andi    $t4,$s4,SSL_PILOT
    beqz    $t4,ssa_tail
     nop
    /* A separate control can sample SI through the cached caller.
       Keep it in registers until the final MI aperture is closed. */
    move    $fp,$t3
    move    $s0,$t1
    move    $s6,$t2
    srl     $t4,$s4,SSA_GATE_SHIFT
    addiu   $t4,$t4,-SSL_PILOT_LEAD
    subu    $v1,$s0,$s5
    addiu   $v1,$v1,-1
    addu    $t4,$t4,$v1
    srl     $v0,$t4,1
    addu    $v0,$v0,$s5
    bal     .Lhalf_gate
     andi   $v1,$t4,1
    mfc0    $t7,$9
    lw      $t8,24($s2)
    mfc0    $a1,$9
    move    $t1,$s0
    move    $t2,$s6
    b       ssa_tail
     move   $t3,$fp

ssl_after_read:
    /* The SI-only poll starts immediately after the primary triplet
       and before any trace store. Keep both sets of brackets in GPRs
       until the first idle read. MI is a subsequent observation. */
    move    $s7,$zero
    move    $s1,$zero
    move    $s3,$zero
    addiu   $s2,$s5,4096
.Lssl_poll:
    lui     $a3,0xa480
    mfc0    $t9,$9
    lw      $v0,24($a3)
    mfc0    $at,$9
    andi    $a3,$v0,3
    beqz    $a3,.Lssl_done
     subu   $a3,$at,$s2
    move    $s7,$t9
    move    $s1,$at
    bltz    $a3,.Lssl_poll
     move   $s3,$v0
.Lssl_done:
    /* Save the final SI read before reusing its temporaries for MI.
       The subsequent MI read checks eventual delivery. */
    spt_record SPT_POST,$t9,$v0,$at
    lui     $a3,0xa430
    mfc0    $t9,$9
    lw      $v0,8($a3)
    mfc0    $at,$9
    spt_record SPT_MI,$t9,$v0,$at
    sw      $s7,SPT_RETURNED($a0)
    sw      $s1,SPT_POLL_STAMPS+8($a0)
    sw      $s3,SPT_VALUES+8($a0)
    andi    $t9,$s4,SSL_PILOT
    beqz    $t9,.Lssl_ri
     nop
    spt_record SPT_PRE,$t7,$t8,$a1
.Lssl_ri:
    lui     $t9,0xa470
    b       .Lssa_spill
     lw     $s3,16($t9)
    .balign 32
ssl_end:

sdt_head:
    mfc0    $v0,$9
    sw      $a1,4($s3)
    mfc0    $at,$9
sdt_probe:
    mfc0    $t0,$9
    lw      $v1,0($s2)
    or      $a2,$v1,$zero
    mfc0    $t1,$9
    sw      $a1,0x200($s1)
    b       1f
     nop
    nor     $v1,$v1,$zero
1:  mfc0    $t2,$9
    jr      $ra
     nop
    nop
sdt_probe_end:
sdt_ops:
    lw      $s2,SPT_PRE($a0)
    or      $v1,$a1,$zero
1:  bnez    $a3,1b
     addiu  $a3,$a3,-1

/* One read with immediate use (VR4300 UM §§4.6.5 and 12.5.4).
   Inner Count taps include the instruction fetches at this PC.
   The identical body is installed in cached RDRAM and halted IMEM. */
ssa_body:
    mfc0    $t0,$9
    lw      $v1,0($s2)
    or      $a2,$v1,$zero
    mfc0    $t1,$9
    jr      $ra
     nop
ssa_body_end:

    .macro spt_cell consumer,word
    lw      \word,24($s2)
    .if \consumer == 0
    or      $v0,$v0,$zero
    nop
    .elseif \consumer == 1
    or      $v0,$v0,\word
    nop
    .else
    nop
    or      $v0,$v0,\word
    .endif
    .endm
    .macro spt_train consumer
    spt_cell \consumer,$v1
    spt_cell \consumer,$a2
    spt_cell \consumer,$a3
    spt_cell \consumer,$at
    jr      $ra
     nop
    .endm
spt_idle:
    .rept SPT_TRAIN_WORDS
    addiu   $v0,$v0,1
    .endr
    jr      $ra
     nop
spt_independent:
    spt_train 0

/* These copied bodies are used only by the SPT1 overlay. */
    .section .rodata.si_serial_poll_turn_private,"a",@progbits
    .balign 4
spt_adjacent:
    spt_train 1
spt_separated:
    spt_train 2

/* SIQ1 uses the SPT1 wrapper and body PCs. This table supplies the
   auxiliary read, the issue-slot witness and the uncached row primer. */
    .pushsection .rodata.si_serial_first_return_ops,"a",@progbits
    .balign 4
    .globl siq_opcodes
siq_opcodes:
    lui     $t8,0xa460
    lw      $t2,20($t8)
    ddivu   $zero,$s2,$s2
    mflo    $t2
    mfc0    $t0,$9
    mfc0    $t1,$9
    lw      $zero,0($s7)
    .popsection

/* Unroll the four-instruction poll into a finite chain in IMEM.
   An idle branch goes directly to its two-instruction return stub.
   Rotate three Count stamps and two raw statuses, so the two last
   observations retain their raw words and enclosing brackets. */
    .altmacro
    .macro spt_poll n,word,stamp
    lw      \word,24($s2)
    andi    $t7,\word,3
    beqz    $t7,.Lidle\n
     mfc0   \stamp,$9
    .endm
    .macro spt_slot word,stamp
    spt_poll %poll_n,\word,\stamp
    .set poll_n,poll_n+1
    .endm
    .macro spt_idle_return n
.Lidle\n:
    jr      $ra
     ori    $v0,$zero,\n+1
    .endm
spt_poll_body:
    .set poll_n,0
    .rept SPT_POLLS/6
    spt_slot $v1,$t0
    spt_slot $at,$t1
    spt_slot $v1,$t2
    spt_slot $at,$t0
    spt_slot $v1,$t1
    spt_slot $at,$t2
    .endr
    jr      $ra
     move   $v0,$zero
    .set poll_n,0
    .rept SPT_POLLS
    spt_idle_return %poll_n
    .set poll_n,poll_n+1
    .endr
spt_poll_end:
    .set pop
