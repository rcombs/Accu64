#include "pi_staging_layout.h"
#include "pi_raw_irq.inc"

    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_pi_stage_code, accu_pi_stage_end, accu_pi_stage_issue, accu_pi_stage_raw, accu_pi_stage_tap
accu_pi_stage_code:
    addiu $sp,$sp,-64
    sd    $s0,0($sp)
    sd    $s1,8($sp)
    sd    $s2,16($sp)
    sd    $s3,24($sp)
    sd    $s4,32($sp)
    sd    $s5,40($sp)
    sd    $s6,48($sp)
    sd    $s7,56($sp)
    move  $s0,$a0
    move  $t0,$a1
    addiu $t1,$a1,accu_pi_stage_end-accu_pi_stage_code
1:  cache 0x14,0($t0)
    addiu $t0,$t0,32
    bne   $t0,$t1,1b
     nop
    lw    $t0,PIB_GATE($s0)
    lw    $t1,PIB_LENGTH($s0)
    lw    $s1,PIB_TAP_AGE($s0)
    lw    $s2,PIB_TAP_ADDR($s0)
    lui   $t3,0xa460
    lui   $a0,0xa430
    addiu $a0,$a0,8
2:  mfc0  $t2,$9
    subu  $t2,$t2,$t0
    bltz  $t2,2b
     nop
    mfc0  $s3,$9
    mfc0  $s4,$9
    mfc0  $s5,$9
accu_pi_stage_issue:
    sw    $t1,12($t3)
    sync
    mfc0  $s6,$9
    lw    $s7,16($t3)
    move  $a1,$s5
    beqz  $s2,accu_pi_stage_raw
     addiu $a2,$s5,PIB_LIMIT-1

    /* Keep the raw IRQ loop separate from this one-shot KSEG1 sample.
       If MI has asserted at the tap, keep the corresponding wider cut. */
    addu  $s1,$s1,$s6
3:  mfc0  $t0,$9
    subu  $t1,$t0,$s1
    bltz  $t1,3b
     nop
    mfc0  $t0,$9
    lw    $t1,0($a0)
    mfc0  $t2,$9
accu_pi_stage_tap:
    lw    $t3,0($s2)
    xor   $t3,$t3,$zero
    mfc0  $t4,$9
    lw    $t5,0($a0)
    mfc0  $t6,$9
    sw    $t0,PIB_TAP($s0)
    sw    $t1,PIB_TAP+4($s0)
    sw    $t2,PIB_TAP+8($s0)
    sw    $t3,PIB_TAP+12($s0)
    sw    $t4,PIB_TAP+16($s0)
    sw    $t5,PIB_TAP+20($s0)
    sw    $t6,PIB_TAP+24($s0)
    andi  $t7,$t1,0x10
    bnez  $t7,5f
     move $v0,$t1
    andi  $t7,$t5,0x10
    bnez  $t7,4f
     move $a1,$t0
    b     accu_pi_stage_raw
     move $a1,$t4
4:  move  $v0,$t5
    b     5f
     move $t2,$t6

    .balign 32
    pi_raw_poll accu_pi_stage_raw
5:  sw    $s3,PIB_PHASE($s0)
    sw    $s4,PIB_PHASE+4($s0)
    sw    $s5,PIB_PHASE+8($s0)
    sw    $s6,PIB_ISSUE_HI($s0)
    sw    $s7,PIB_BUSY($s0)
    sw    $a1,PIB_RAW($s0)
    sw    $t2,PIB_RAW+4($s0)
    sw    $v0,PIB_MI($s0)
    ld    $s0,0($sp)
    ld    $s1,8($sp)
    ld    $s2,16($sp)
    ld    $s3,24($sp)
    ld    $s4,32($sp)
    ld    $s5,40($sp)
    ld    $s6,48($sp)
    ld    $s7,56($sp)
    jr    $ra
     addiu $sp,$sp,64
    .balign 32
accu_pi_stage_end:

    .globl accu_pi_stage_rise, accu_pi_stage_rise_end
accu_pi_stage_rise:
    /* a0 = output bracket, a1 = copied entry, a2 = timeout in Count.
       Warm both the ordinary poll and the edge path before sampling.
       Keep the preceding low sample in registers through the next read. */
    addiu $t0,$a1,accu_pi_stage_rise_end-accu_pi_stage_rise
.Lpib_warm:
    cache 0x14,0($a1)
    addiu $a1,$a1,32
    bne   $a1,$t0,.Lpib_warm
     nop
    lui   $t0,0xa470
    lui   $t1,3                  /* RI refresh enable and BANK mask */
    lui   $t2,2                  /* refresh enabled, BANK low */
    move  $t3,$zero              /* no prior sample */
    move  $t4,$zero
    mfc0  $t5,$9
    addu  $a2,$a2,$t5
    .balign 32
.Lpib_bank_poll:
    mfc0  $t5,$9
    lw    $t6,16($t0)
    mfc0  $t7,$9
    and   $t6,$t6,$t1
    sltu  $t8,$t6,$t2
    bnez  $t8,.Lpib_no_rise
     subu $t8,$t7,$a2
    bne   $t6,$t1,.Lpib_next_poll
     nop
    beq   $t3,$t2,.Lpib_rise_found
     nop
.Lpib_next_poll:
    move  $t3,$t6
    bltz  $t8,.Lpib_bank_poll
     move $t4,$t5
.Lpib_no_rise:
    jr    $ra
     move $v0,$zero
.Lpib_rise_found:
    sw    $t4,0($a0)
    sw    $t7,4($a0)
    jr    $ra
     ori  $v0,$zero,1
    .balign 32
accu_pi_stage_rise_end:

#include "pi_drain_layout.h"
#include "cpu/count_phase_gate.inc"

    .balign 32
    .globl pbd_runner, pbd_offer, pbd_poll, pbd_cause_tap, pbd_cursor_tap
    .globl pcs_warm_end, pcs_before_prime, pcs_anchor
    .globl pcs_prime_branch
    .globl pbd_launch_phase
    .globl pbp_after_offer
    .globl pbd_save
    .globl ppr_prime_resume
pbd_runner:
    /* a0 = fixed scratch, a1 = cached image base. Every memory operand
       after the page prime and before the exit is either the WR_LEN
       store or the selected one-shot register read. */
    move    $t0,$sp
    addiu   $sp,$a0,PBD_STACK_TOP-80
    sd      $t0,0($sp)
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
    move    $t0,$a1
pcs_warm_end:
    addiu   $t1,$a1,PBD_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    lw      $a2,PBD_LENGTH($s0)
    lw      $t1,PBD_PRIME($s0)
    lw      $s1,PBD_TAP_AGE($s0)
    lw      $s2,PBD_TAP_ADDR($s0)
    addiu   $t9,$a1,.Lpbd_pad-pbd_runner+20
    lui     $v1,0xa460
pcs_before_prime:
    lui     $t0,0xa470
    lw      $s7,16($t0)
.Lpcs_prime:
ppr_prime_resume:
    mfc0    $fp,$9
    lw      $s6,0($t1)
    xor     $s6,$s6,$zero
    mfc0    $s5,$9
pbd_launch_phase:
    move    $a3,$zero
    accu_count_phase_jump
.Lpbd_pad:
    .rept 5
    nop
    .endr
    b       .Lpbd_launch
     nop
.Lpbd_launch:
    /* Count is half-rate (VR4300 User's Manual §6.3.3). This
       triplet recovers the actual CPU half at the opening stamp. */
    mfc0    $a0,$9
    nop
    nop
    mfc0    $a1,$9
    nop
    nop
    nop
    nop
    mfc0    $s3,$9
pbd_offer:
    sw      $a2,12($v1)
    sync
    mfc0    $s4,$9

pbp_after_offer:
    move    $a3,$s3
    lui     $t0,1
    addu    $a2,$s4,$t0
    move    $t5,$zero
    move    $t6,$zero
    beqz    $s1,pbd_poll
     move   $t7,$zero
    addu    $s1,$s1,$s4
2:  mfc0    $t0,$9
    subu    $t0,$t0,$s1
    bltz    $t0,2b
     nop
    beqz    $s2,3f
     nop
    mfc0    $t5,$9
pbd_cursor_tap:
    lw      $t6,0($s2)
    xor     $t6,$t6,$zero
    mfc0    $t7,$9
    b       pbd_poll
     nop
3:  mfc0    $t5,$9
pbd_cause_tap:
    mfc0    $t6,$13
    mfc0    $t7,$9
    andi    $t0,$t6,0x400
    bnez    $t0,4f
     move   $v0,$t6
    b       pbd_poll
     move   $a3,$t5
4:  move    $t2,$t7
    b       5f
     nop

    .balign 32
pbd_poll:
    mfc0    $t1,$9
    mfc0    $v0,$13
    mfc0    $t2,$9
    andi    $t0,$v0,0x400
    bnez    $t0,5f
     subu   $t0,$t2,$a2
    bltz    $t0,pbd_poll
     move   $a3,$t1
5:
.Lpbd_save:
pbd_save:
    sw      $s7,PBD_RI($s0)
    sw      $fp,PBD_PRIME_LO($s0)
    sw      $s5,PBD_PRIME_HI($s0)
    sw      $s6,PBD_PRIME_DATA($s0)
    sw      $a0,PBD_PHASE($s0)
    sw      $a1,PBD_PHASE+4($s0)
    sw      $s3,PBD_PHASE+8($s0)
    sw      $s4,PBD_ISSUE_HI($s0)
    sw      $t5,PBD_TAP($s0)
    sw      $t6,PBD_TAP+4($s0)
    sw      $t7,PBD_TAP+8($s0)
    sw      $a3,PBD_RAW($s0)
    sw      $t2,PBD_RAW+4($s0)
    sw      $v0,PBD_CAUSE($s0)
    ld      $t0,0($sp)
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
     move   $sp,$t0
    .org pbd_runner + PBD_CODE_BYTES

    /* PCS1 installs this pre-prime branch in its local copy. The original
       PBD1 instructions and the common prime, offer and observer PCs stay
       fixed. Do all RI polling before the final uncached RDRAM LW. */
pcs_anchor:
    lui     $t0,0xa470
    lw      $t2,16($t0)
    mfc0    $t3,$9
    ori     $t7,$zero,PCS_RI_LIMIT
    addu    $t3,$t3,$t7
    lui     $t8,1
6:  mfc0    $t4,$9
    lw      $t5,16($t0)
    mfc0    $t6,$9
    xor     $t7,$t2,$t5
    bne     $t7,$t8,7f
     and    $t7,$t5,$t8
    bnez    $t7,8f
     nop
7:  subu    $t7,$t6,$t3
    bltz    $t7,6b
     move   $t2,$t5
    b       9f
     nop
8:  sw      $t4,PCS_RI_EDGE($s0)
    sw      $t6,PCS_RI_EDGE+4($s0)
9:  lw      $t3,PCS_RI_AGE($s0)
    addu    $t6,$t6,$t3
10: mfc0    $t7,$9
    subu    $t7,$t7,$t6
    bltz    $t7,10b
     nop
pcs_prime_branch:
    b       .Lpcs_prime
     lw     $s7,16($t0)
    .org pbd_runner + PCS_CODE_BYTES

    /* PBV1 keeps the PCS1 stopped prelude and the same prime, WR_LEN
       and held Cause PCs in all four video modes. The running prelude
       anchors on the exact VI 190->192 read transition, before the
       final RI read and RDRAM prime. No VI reads follow the prime. */
    .globl pbv_anchor
pbv_anchor:
    lw      $t8,PBV_TARGET_LINE($s0)
    beqz    $t8,pcs_anchor
     lui    $t0,0xa440
    mfc0    $t3,$9
    li      $t7,PBV_BEAM_LIMIT
    addu    $t3,$t3,$t7
    addiu   $v0,$t8,-2
    move    $t2,$zero
1:  mfc0    $t4,$9
    lw      $t5,16($t0)
    andi    $t7,$t5,0x3fe
    bne     $t7,$v0,3f
     mfc0   $t6,$9
    move    $a0,$t4
    move    $a3,$t5
    b       1b
     move   $t2,$t7
3:  bne     $t7,$t8,4f
     nop
    beq     $t2,$v0,5f
     nop
4:  subu    $t7,$t6,$t3
    bltz    $t7,1b
     move   $t2,$zero
    b       6f
     nop
5:  sw      $a0,PCS_RI_EDGE($s0)
    sw      $t6,PCS_RI_EDGE+4($s0)
    sw      $a3,PBV_BEAM_BEFORE($s0)
    sw      $t5,PBV_BEAM_BEFORE+4($s0)
6:  lw      $t3,PCS_RI_AGE($s0)
    addu    $t6,$t6,$t3
7:  mfc0    $t7,$9
    subu    $t7,$t7,$t6
    bltz    $t7,7b
     nop
    lui     $t0,0xa470
    b       .Lpcs_prime
     lw     $s7,16($t0)
    .org pbd_runner + PBV_CODE_BYTES

    .globl pbp_dispatch, pbp_cause_poll, pbp_dense_poll, pbp_sparse_poll
pbp_dispatch:
    move    $a3,$s3
    lui     $t0,PBP_TIMEOUT_HI
    addu    $a2,$s4,$t0
    move    $t4,$zero
    move    $t6,$zero
    beqz    $s1,.Lpbp_cause_prepare
     move   $t7,$zero
    addiu   $t0,$s1,-1
    bnez    $t0,pbp_sparse_poll
     nop
    b       pbp_dense_poll
     nop

.Lpbp_cause_prepare:
    /* Eight CPU clocks separate the reference stamp and first poll.
       Subsequent negative visits use the original PBD1 eight clocks. */
    mfc0    $t6,$9
    .rept 7
    nop
    .endr
pbp_cause_poll:
    mfc0    $t1,$9
    mfc0    $v0,$13
    mfc0    $t2,$9
    andi    $t0,$v0,0x400
    bnez    $t0,.Lpbp_cause_done
     subu   $t0,$t2,$a2
    bltz    $t0,pbp_cause_poll
     move   $a3,$t1
.Lpbp_cause_done:
    subu    $t6,$t1,$t6
    srl     $t6,$t6,2
    move    $t5,$t1
    addiu   $t7,$a3,1
    move    $s1,$t1
    move    $s2,$t2
    b       .Lpbp_save
     move   $t3,$v0

    /* PI_STATUS bit 0 is DMA busy (N64 Programming Manual, rcp.h).
       A continuing iteration has twelve explicit instructions plus
       the padding. No data traffic other than the one register read. */
    .macro pbp_status name, clocks
    .balign 32
\name:
    mfc0    $t1,$9
    lw      $v0,0($s2)
    andi    $t0,$v0,1
    mfc0    $t2,$9
    beqz    $t0,.Lpbp_status_done
     addiu  $t6,$t6,1
    subu    $t0,$t2,$a2
    bgez    $t0,.Lpbp_status_done
     move   $t4,$v0
    .rept \clocks-12
    nop
    .endr
    move    $t7,$t2
    b       \name
     move   $a3,$t1
    .endm
    pbp_status pbp_dense_poll,32
    pbp_status pbp_sparse_poll,128

.Lpbp_status_done:
    move    $t5,$t1
    mfc0    $s1,$9
    mfc0    $t3,$13
    mfc0    $s2,$9
.Lpbp_save:
    sw      $t4,PBP_LAST_VALUE($s0)
    sw      $s1,PBP_CAUSE_OPEN($s0)
    sw      $s2,PBP_CAUSE_CLOSE($s0)
    b       .Lpbd_save
     sw     $t3,PBP_END_CAUSE($s0)
    .org pbd_runner + PBP_CODE_BYTES

    .globl pbr_dispatch, pbr_entry, pbr_poll, pbr_read, pbr_cause, pbr_save_jump
pbr_dispatch:
    lui     $t0,PBP_TIMEOUT_HI
    addu    $a2,$s4,$t0
    move    $a3,$s3
    move    $t6,$zero
    mfc0    $t4,$9
pbr_entry:
    b       pbr_poll
     nop

    /* Continuing visits have 32 instruction slots before MMIO return
       time. The backedge can enter at two NOPs before the same poll PC.
       Cause.IP2 (VR4300 User's Manual §6.3.6) terminates each visitor.
       Keep the last two read apertures in registers through completion. */
    .balign 32
    .space 24
    nop
    nop
pbr_poll:
    mfc0    $t1,$9
pbr_read:
    lw      $v1,0($s2)
    mfc0    $t9,$9
pbr_cause:
    mfc0    $v0,$13
    mfc0    $t2,$9
    andi    $t0,$v0,0x400
    bnez    $t0,.Lpbr_done
     addiu  $t6,$t6,1
    subu    $t0,$t2,$a2
    bgez    $t0,.Lpbr_done
     nop
    .rept 17
    nop
    .endr
    move    $t7,$t1
    move    $t8,$v0
    jr      $s1
     move   $a3,$t9
.Lpbr_done:
    sw      $t4,PBP_LAST_VALUE($s0)
    sw      $t9,PBP_CAUSE_OPEN($s0)
    sw      $t2,PBP_CAUSE_CLOSE($s0)
    sw      $v0,PBP_END_CAUSE($s0)
    sw      $t8,PBR_PREV_CAUSE($s0)
pbr_save_jump:
    b       .
     move   $t5,$t1
    .org pbr_dispatch + PBR_CODE_BYTES - PCS_CODE_BYTES

    /* Optional prewarmed backedge extension. Enter after the unused
       NOPs. The branch reaches the selected opening stamp in scratch. */
    .globl pep_return
    .rept 12
    nop
    .endr
pep_return:
    b       .
     nop
    .org pbr_dispatch + PEP_CODE_BYTES - PCS_CODE_BYTES

#include "pi_rom_word_layout.h"

    .balign 32
    .globl prw_image, prw_end, prw_preread, prw_load, prw_slot, prw_use
    .globl prw_read_word, prw_read_second, prw_consume, prw_read_status
prw_image:
    /* a0 = outputs, a1 = code base, a2 = second word, a3 = Count phase.
       Keep the measured instruction addresses unchanged. */
    addiu   $sp,$sp,-16
    sd      $s0,0($sp)
    b       .Lprw_warm
     sd     $s1,8($sp)
    .org prw_image + 0x18
.Lprw_prepare:
    addiu   $t9,$a1,.Lprw_pad-prw_image+20
    ori     $t0,$zero,PRW_SEED
    ori     $a1,$zero,PRW_SEED
    ori     $v1,$zero,PRW_SEED
    lui     $v0,0xb000
    lui     $t2,0xa460
    mfc0    $t5,$9
prw_preread:
    nop
    mfc0    $t8,$9
    accu_count_phase_jump
.Lprw_pad:
    .rept 5
    nop
    .endr
    b       .Lprw_open
     nop
.Lprw_open:
    /* CP0 Count runs at half the CPU clock (VR4300 manual §6.3.3).
       These stamps recover the CPU half and modulo-three Count phase. */
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $t7,$9
prw_load:
    nop
prw_slot:
    nop
    mfc0    $t9,$9
    nop
    nop
    nop
    nop
prw_use:
    nop
    mfc0    $t2,$9
    sw      $t3,PRW_OPEN0($a0)
    sw      $t4,PRW_OPEN1($a0)
    sw      $t7,PRW_OPEN2($a0)
    sw      $t9,PRW_EARLY($a0)
    sw      $t2,PRW_LATE($a0)
    sw      $t5,PRW_PRE_OPEN($a0)
    sw      $t8,PRW_PRE_CLOSE($a0)
    sw      $v1,PRW_PRE_STATUS($a0)
    sw      $t0,PRW_FIRST($a0)
    sw      $a1,PRW_SECOND($a0)
    sw      $t1,PRW_USED($a0)
    sw      $s0,PRW_BANK_LO($a0)
    sw      $s1,PRW_BANK_HI($a0)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    jr      $ra
     addiu  $sp,$sp,16

.Lprw_warm:
    move    $t0,$a1
    addiu   $t1,$a1,PRW_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    /* Bracket a rising RI BANK edge before the timed access. No RI
       or stack access occurs from the final gate through the late stamp. */
    lui     $t2,0xa470
    lui     $t6,1
    mfc0    $s0,$9
    lw      $t1,16($t2)
    addiu   $t7,$s0,20000
2:  mfc0    $t0,$9
    lw      $t3,16($t2)
    mfc0    $s1,$9
    xor     $t5,$t1,$t3
    and     $t5,$t5,$t3
    and     $t5,$t5,$t6
    bnez    $t5,3f
     subu   $t4,$s1,$t7
    move    $s0,$t0
    bltz    $t4,2b
     move   $t1,$t3
    move    $s0,$s1
3:  addiu   $t4,$s1,PRW_REFRESH_LEAD
    /* Skip a launch that would wrap raw Count during phase selection.
       The next rising edge is still within the original timeout. */
    sltiu   $t5,$t4,-128
    bnez    $t5,4f
     subu   $t5,$s1,$t7
    move    $s0,$t0
    bltz    $t5,2b
     move   $t1,$t3
    move    $s0,$s1
4:  mfc0    $t5,$9
    subu    $t5,$t5,$t4
    bltz    $t5,4b
     nop
    b       .Lprw_prepare
     nop
    .org prw_image + PRW_CODE_BYTES
prw_end:

    /* Instructions patched into the reserved slots before warming. */
prw_read_word:
    lw      $t0,4($v0)
prw_read_second:
    lw      $a1,0($a2)
prw_consume:
    xori    $t1,$t0,PRW_SALT
prw_read_status:
    lw      $v1,16($t2)

#include "pi_refresh_drain_program.inc"
#include "pi_refresh_guard_program.inc"
#include "pi_terminal_sample_program.inc"

#include "pi_single_drain_program.inc"
#include "pi_command_cut_program.inc"

    .section .rodata.accu64.after_scopes.final.195.pi_page_reopen,"a",@progbits
    .balign 32
    .globl ppr_gate, ppr_gate_end, ppr_prepare, ppr_return_prime
    .globl ppr_poll_start, ppr_choose_delay, ppr_return_poll, ppr_end
ppr_gate:
    move    $a3,$zero
    accu_count_phase_jump $v0
ppr_gate_end:

    .balign 32
ppr_prepare:
    lw      $v0,PPR_ORIGIN($s0)
    lw      $t2,PPR_TARGET($s0)
    lui     $t0,0xa470
1:  mfc0    $t3,$9
    subu    $t3,$t3,$t2
    bltz    $t3,1b
     nop
ppr_return_prime:
    b       ppr_return_prime
     lw     $s7,16($t0)

ppr_poll_start:
    move    $a3,$s3
    lui     $t0,1
    addu    $a2,$s4,$t0
    move    $t5,$zero
    move    $t6,$zero
ppr_choose_delay:
    b       ppr_return_poll
     move   $t7,$zero
    .rept 6
    nop
    .endr
ppr_return_poll:
    b       ppr_return_poll
     nop
    .org ppr_prepare + PPR_CODE_BYTES - PBD_CODE_BYTES
ppr_end:
