#include "ai_refill_arbiter.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.afr_image,"a",@progbits
    .balign 32
    .globl accu_afr_image, accu_afr_end, accu_afr_open, accu_afr_offer, accu_afr_sp_early
    .globl accu_afr_sp_late, accu_afr_tap
    .globl accu_afr_warm_end, accu_afr_dac_gate
    .globl accu_ars_dac_gate, accu_ars_end, accu_ars_warm_end
accu_afr_image:
    addiu   $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $fp,64($sp)
    sd      $ra,72($sp)
    lw      $s2,AFR_SP_AGE($a0)
    lw      $s3,AFR_TAP_ADDRESS($a0)
    lw      $s4,AFR_TAP_AGE($a0)
    lw      $s5,AFR_LENGTH($a0)
    lw      $s6,AFR_NEXT($a0)
    lw      $s7,AFR_ORIGIN($a0)
    lw      $a3,AFR_PHASE($a0)
    lw      $fp,AFR_DAC_GATE($a0)
    lw      $a0,AFR_PRIME($a0)
    lui     $s0,0xa450
    lui     $s1,0xa404
    move    $t1,$a2
accu_afr_warm_end:
    addiu   $t0,$a2,accu_afr_end-accu_afr_image
1:
    cache   0x14,0($t1)
    addiu   $t1,$t1,32
    bne     $t1,$t0,1b
     nop

    /* The read-only rising BANK bracket precedes all AI and SP work.
       This prime is the last intentional RDRAM reference before the
       phase-selected opening (VR4300 User's Manual §6.3.3). */
    ori     $ra,$zero,512
.Lbank:
    sru_refresh_poll 2048
    move    $k0,$v0
    move    $k1,$t7
    lw      $t0,0($a0)
    mfc0    $t1,$9
    lw      $at,12($s0)
    mfc0    $t2,$9
accu_afr_dac_gate:
    beqz    $fp,.Lbank_ready
     nop

    /* Acquire the divider slice before offering either descriptor.
       Waiting occurs with both requesters idle and before any sampled
       trial starts. The export records the divider actually observed. */
    andi    $t3,$at,0xffff
    andi    $t4,$fp,0xffff
    subu    $t3,$t3,$t4
    addiu   $t3,$t3,20
    sltiu   $t3,$t3,41
    beqz    $t3,.Lbank_next
     lui    $t4,0xf
    xor     $t5,$at,$fp
    and     $t5,$t5,$t4
    beqz    $t5,.Lbank_ready
     nop
.Lbank_next:
    addiu   $ra,$ra,-1
    bnez    $ra,.Lbank
     nop
.Lbank_ready:
    move    $ra,$t1
    move    $fp,$t2
    xori    $a0,$t0,AFR_XOR
    addiu   $t9,$a2,.Lslide-accu_afr_image+20
    move    $a2,$v1
    accu_count_phase_jump $s7
.Lslide:
    .rept 5
    nop
    .endr
    b       accu_afr_open
     nop

    .balign 32
accu_afr_open:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    move    $a3,$fp

    move    $t5,$zero
    bgez    $s2,.Lai
     move   $t6,$zero
    ori     $v0,$zero,7
    mfc0    $t5,$9
accu_afr_sp_early:
    sw      $v0,8($s1)
    sync
    mfc0    $t6,$9
    subu    $v1,$t6,$s2
.Learly_wait:
    mfc0    $v0,$9
    nop
    subu    $v0,$v0,$v1
    bltz    $v0,.Learly_wait
     nop

.Lai:
    beqz    $s5,.Lno_ai
     mfc0   $t3,$9
accu_afr_offer:
    sw      $s5,4($s0)
    sync
.Lno_ai:
    mfc0    $t4,$9
    move    $fp,$zero
    move    $s5,$zero
    beqz    $s6,.Lsp
     move   $s7,$zero

    /* The successor is already in the FIFO before the later contender.
       Read and acknowledge the first admission separately from the
       one-shot observation at the possible promotion. */
    addiu   $v1,$t4,AFR_QUEUE_AGE
.Lqueue_wait:
    mfc0    $v0,$9
    nop
    subu    $v0,$v0,$v1
    bltz    $v0,.Lqueue_wait
     nop
    sw      $s6,0($s0)
    sync
    ori     $v0,$zero,AFR_NEXT_BYTES
    mfc0    $s6,$9
    sw      $v0,4($s0)
    sync
    mfc0    $fp,$9
    lw      $s5,12($s0)
    lui     $v0,0xa430
    lw      $s7,8($v0)
    sw      $zero,12($s0)
    sync

.Lsp:
    lui     $v0,0x7fff
    ori     $v0,$v0,0xffff
    beq     $s2,$v0,.Ltap_gate
     addu   $v1,$t4,$s2
    bltz    $s2,.Ltap_gate
     nop
.Lsp_wait:
    mfc0    $v0,$9
    nop
    subu    $v0,$v0,$v1
    bltz    $v0,.Lsp_wait
     nop
    ori     $v0,$zero,7
    mfc0    $t5,$9
accu_afr_sp_late:
    sw      $v0,8($s1)
    sync
    mfc0    $t6,$9

.Ltap_gate:
    addu    $s4,$t4,$s4
.Ltap_wait:
    mfc0    $v0,$9
    nop
    subu    $v0,$v0,$s4
    bltz    $v0,.Ltap_wait
     nop
    mfc0    $t7,$9
accu_afr_tap:
    lw      $t9,0($s3)           /* Separate dependent row/data or MMIO visit. */
    xori    $t9,$t9,AFR_XOR
    mfc0    $t8,$9

    sw      $k0,AFR_BANK_LO($a1)
    sw      $k1,AFR_BANK_HI($a1)
    sw      $a2,AFR_BANK_OK($a1)
    sw      $t0,AFR_OPEN($a1)
    sw      $t1,AFR_OPEN+4($a1)
    sw      $t2,AFR_OPEN+8($a1)
    sw      $t3,AFR_OFFER_LO($a1)
    sw      $t4,AFR_OFFER_HI($a1)
    sw      $t5,AFR_SP_LO($a1)
    sw      $t6,AFR_SP_HI($a1)
    sw      $t7,AFR_TAP_LO($a1)
    sw      $t8,AFR_TAP_HI($a1)
    sw      $t9,AFR_VALUE($a1)
    sw      $at,AFR_DAC($a1)
    sw      $a0,AFR_PRIMED($a1)
    sw      $s6,AFR_QUEUE_LO($a1)
    sw      $fp,AFR_QUEUE_HI($a1)
    sw      $s5,AFR_QUEUE_STATUS($a1)
    sw      $s7,AFR_QUEUE_MI($a1)
    sw      $ra,AFR_DAC_LO($a1)
    sw      $a3,AFR_DAC_HI($a1)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $fp,64($sp)
    ld      $ra,72($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32
accu_afr_end:
    /* ARS1 looks for a fresh BANK with enough runway for a short DAC
       countdown gate. The broader search makes a BANK polling slip
       harmless. The second poll gives a narrow phase at the same
       offer PC. Other AI_STATUS bits can persist while the FIFO is
       idle. Keep them in the sample and gate only on the DAC channel. */
accu_ars_dac_gate:
    lui     $t4,0x8
    xor     $t5,$at,$fp
    and     $t5,$t5,$t4
    bnez    $t5,.Lars_retry
     andi   $t9,$at,0xffff
    move    $v0,$t2
    andi    $t4,$fp,0xffff
    subu    $t3,$t9,$t4
    addiu   $t3,$t3,-48
    sltiu   $t3,$t3,201
    beqz    $t3,.Lars_retry
     ori    $t5,$zero,96
    addiu   $t4,$t4,ARS_DAC_MARGIN
1:  mfc0    $t1,$9
    lw      $at,12($s0)
    mfc0    $t2,$9
    andi    $t6,$at,0xffff
    sltu    $t3,$t4,$t6
    bnez    $t3,2f
     addiu  $t5,$t5,-1
    subu    $t3,$t4,$t6
    sltiu   $t7,$t3,2*ARS_DAC_MARGIN+1
    bnez    $t7,.Lars_confirm
     nop
    /* A small undershoot missed this slice. A discontinuity larger
       than two polls is a bad idle STATUS sample (hardware captured
       0x007e in place of the 0x0380 slice). Keep looking while idle. */
    sltiu   $t7,$t3,64
    bnez    $t7,.Lars_retry
     nop
2:
    bnez    $t5,1b
     nop
    b       .Lars_retry
     nop
.Lars_confirm:
    /* STATUS counts down at twice the NTSC video clock. Check its
       progress against Count since the first reading. The 2+1/16
       approximation and both MMIO read brackets fit in 26 ticks. */
    subu    $t3,$t2,$v0
    sll     $t7,$t3,1
    srl     $t3,$t3,4
    addu    $t7,$t7,$t3
    subu    $t3,$t9,$t6
    subu    $t3,$t3,$t7
    addiu   $t3,$t3,26
    sltiu   $t3,$t3,53
    bnez    $t3,.Lbank_ready
     nop
.Lars_retry:
    addiu   $ra,$ra,-1
    bnez    $ra,.Lbank
     nop
    b       .Lbank_ready
     move   $v1,$zero
    .balign 32
accu_ars_end:
accu_ars_warm_end:
    addiu   $t0,$a2,accu_ars_end-accu_afr_image
    .set pop
