#include "sysad_ingress_pressure_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_sip_start, accu_sip_end, accu_sip_offer, accu_sip_open
    .globl accu_sip_first, accu_sip_close, accu_sip_ops
    .globl accu_sip_drain, accu_sip_spill
    .globl accu_sdp_first_data, accu_sdp_last_data, accu_sdp_ops
    .globl accu_spp_peer_setup, accu_spp_peer_setup_end, accu_spp_peer_load
    .globl accu_sig_gate_setup, accu_sig_gate, accu_sig_prime, accu_sig_prime_end
    .globl accu_sip_ram_prime_gate
    .globl accu_sip_ri_age

    .macro sip_ram_prime
    lw      $t0,SIG_PRIME_WORD($s0)
    li      $t2,SIG_PRIME
    mfc0    $t0,$9
    lw      $t1,0($t2)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    sw      $t0,SIG_PRIME_LO($s0)
    sw      $t2,SIG_PRIME_HI($s0)
    sw      $t1,SIG_PRIME_WORD($s0)
    .endm

accu_sip_start:
    addiu   $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    move    $s0,$a0
    lw      $s1,SIP_ORIGIN($s0)
    lw      $a3,SIP_PHASE($s0)
    lw      $a2,SIP_RUNWAY($s0)
    lw      $a1,SIP_LENGTH($s0)
    lui     $a0,0xa404
    li      $s2,SIP_DMEM
    li      $s3,SIP_MI_VERSION
accu_spp_peer_setup:
    li      $s4,SIP_RAM
    li      $s5,SIP_WORD
    dsll32  $t0,$s5,0
    or      $s5,$s5,$t0
accu_spp_peer_setup_end:
    li      $t0,SIP_CODE
    addiu   $t1,$t0,accu_sip_end-accu_sip_start
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    sru_refresh_poll
    beqz    $v1,.Lreturn
     nop
    sw      $v0,SIP_BANK($s0)
    sw      $t7,SIP_BANK+4($s0)
    lw      $t4,16($t9)
    sw      $t4,SIP_BANK+8($s0)
accu_sip_ri_age:
    addiu   $t7,$t7,SIP_RI_AGE
2:  mfc0    $t0,$9
    subu    $t0,$t0,$t7
    bltz    $t0,2b
     nop

accu_sig_gate_setup:
    li      $t9,SIP_CODE
    addiu   $t9,$t9,.Lgate_end-accu_sip_start
accu_sig_gate:
    accu_count_phase_jump $s1
    .space  20,0
.Lgate_end:
    b       .Loffer_stamp
     nop
.Loffer_stamp:
    mfc0    $s6,$9
    nop
    nop
accu_sip_offer:
    sw      $a1,8($a0)
    mfc0    $s7,$9
accu_sdp_first_data:
    move    $v0,$zero
    jr      $a2
accu_sdp_last_data:
     move   $v1,$zero
    .space  4*SIP_LEAD,0
accu_sip_open:
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
accu_sip_first:
    .space  4*SIP_SLOTS,0
    nop
    nop
    nop
    nop
    nop
accu_sip_close:
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
    /* The installer appends a jump back to the common spill path. */
    .space  8,0
accu_sip_spill:
    /* Leave the local DMA port alone after an early cut. In particular,
       the RI readback belongs after DMA, outside the cached sampler. */
    addiu   $t2,$t8,160
4:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,4b
     nop
    sync
    lw      $zero,0($s3)
    sw      $s6,SIP_OFFER($s0)
    sw      $s7,SIP_OFFER+4($s0)
    sw      $t3,SIP_STAMP($s0)
    sw      $t4,SIP_STAMP+4($s0)
    sw      $t5,SIP_STAMP+8($s0)
    sw      $t6,SIP_STAMP+12($s0)
    sw      $t7,SIP_STAMP+16($s0)
    sw      $t8,SIP_STAMP+20($s0)
    sw      $v0,SIP_VALUE($s0)
    sw      $v1,SIP_DRAIN($s0)
    mfc0    $t6,$28
    mfc0    $t7,$29
    li      $t0,SIP_CODE
    addiu   $t1,$t0,(accu_sip_spill-accu_sip_start+31)&-32
    addiu   $t0,$t0,(accu_sip_offer-accu_sip_start)&-32
    li      $t2,(SIP_CODE&0x1ffff000)>>4 | 0x80
    move    $a1,$zero
3:  cache   0x04,0($t0)
    addiu   $t0,$t0,32
    nop
    nop
    mfc0    $t3,$28
    li      $t4,0x0fffff80
    and     $t3,$t3,$t4
    xor     $t3,$t3,$t2
    or      $a1,$a1,$t3
    bne     $t0,$t1,3b
     nop
    mtc0    $t6,$28
    mtc0    $t7,$29
    sw      $a1,SIP_TAGS($s0)
.Lreturn:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     addiu  $sp,$sp,80

accu_sip_ram_prime_gate:
    sip_ram_prime
    li      $t9,SIP_CODE
    addiu   $t9,$t9,.Lgate_end-accu_sip_start
    b       accu_sig_gate
     nop
    .balign 32
accu_sip_end:

/* Installed beyond the executed A/gap/B slots. Warm the result line
   before the uncached primer, then record the primer without leaving
   the cached scratch line before the phase gate. */
accu_sig_prime:
    sip_ram_prime
accu_sig_prime_end:
    .balign 32

    /* Complete opcode pairs keep each successor and dependent use in
       the same slots. The SP observer never runs with a store train. */
accu_sip_ops:
    sw      $s5,0($s2)
    sd      $s5,0($s2)
    ori     $v0,$zero,0x351d
    or      $v0,$v0,$zero
    lw      $v0,0($s3)
    or      $v0,$v0,$zero
    sw      $s5,0($s4)
    ori     $v0,$zero,0x351d
    lw      $v0,16($a0)
    or      $v0,$v0,$zero
accu_sip_drain:
    sync
    lw      $v1,0($s3)
    or      $v1,$v1,$zero

/* Alternate three-slot train for SDP1. The two post values are already
   live at the opening. The RAM word comes from SIP1's preserved $s5. */
accu_sdp_ops:
    ori     $v0,$zero,SDP_FIRST_WORD
    ori     $v1,$zero,SDP_LAST_WORD
    sw      $v0,0($s2)
    sw      $v1,8($s2)
    sw      $s5,0($s4)
    lw      $v0,16($a0)

accu_spp_peer_load:
    lw      $s4,SPP_PEER_ADDR($s0)
    lw      $s5,SPP_PEER_DATA($s0)

    .globl accu_spln_data
/* Keep the offer-to-open instruction count while using full SW words. */
accu_spln_data:
    move    $v0,$s5
    move    $v1,$s4
    .globl accu_sdr_write_offer
accu_sdr_write_offer:
    sw      $a1,12($a0)           /* SDP follow-up: SP_WR_LEN. */

    .globl accu_aow_release, accu_aow_release_end
accu_aow_release:
    lw      $t1,AOW_LAUNCH($s0)
    lw      $zero,AOW_RELEASE_LO($s0)
    mfc0    $t0,$9
    nop
    nop
    sw      $t1,16($a0)
    mfc0    $t2,$9
    sw      $t0,AOW_RELEASE_LO($s0)
    sw      $t2,AOW_RELEASE_HI($s0)
accu_aow_release_end:

    /* RSP Programmer's Guide pp. 43, 82 and 96. Leave two scalar slots
       between MFC0 and use. Samples stay in scalar registers. */
    .balign 8
    .globl accu_aow_worker, accu_aow_samples, accu_aow_samples_end
    .globl accu_aow_worker_end, accu_aow_dry
accu_aow_worker:
    or      $10,$0,$0
    or      $11,$0,$0
accu_aow_samples:
    .irp history,10,11
    .rept AOW_BITS
    mfc0    $8,$6                 /* SP_DMA_BUSY */
    sll     $\history,$\history,1
    nop
    or      $\history,$\history,$8
    .endr
    .endr
accu_aow_samples_end:
    /* Give the CPU time to finish the shared post sampler and take
       a negative MI cut before BREAK, without moving a BUSY sample. */
    ori     $9,$0,160
2:  addiu   $9,$9,-1
    bnez    $9,2b
     nop
    .rept 352
    nop
    .endr
    mfc0    $8,$6
    nop
1:  mfc0    $9,$6
    nop
    nop
    bnez    $9,1b
     nop
    sw      $10,AOW_REPORT($0)
    sw      $11,AOW_REPORT+4($0)
    sw      $8,AOW_REPORT+8($0)
    ori     $9,$0,AOW_TOKEN
    sw      $9,AOW_REPORT+12($0)
    break   0
     nop
accu_aow_worker_end:
accu_aow_dry:
    or      $8,$0,$0

    .globl accu_grt_ops
/* The third slot selects a receiver. The otherwise unused B-value
   preload provides the VI base in the existing offer delay slot. */
accu_grt_ops:
    lui     $v1,0xa440
    lw      $v0,16($a0)
    lw      $v0,4($s3)
    lw      $v0,12($v1)

    .globl accu_ifl_taps, accu_ifl_taps_end, accu_ifl_save, accu_ifl_save_end
/* Advance through register-only padding after the dependent first
   read. The pair resolves the CPU Count half at the second issue. */
accu_ifl_taps:
    mfc0    $a1,$9
    nop
    nop
    mfc0    $a2,$9
    nop
    lw      $v1,16($a0)
    or      $v1,$v1,$zero
accu_ifl_taps_end:
/* Run after all timed instructions. The caller patches the jump
   back to the original delayed drain and spill. */
accu_ifl_save:
    sw      $a1,AOW_LAUNCH($s0)
    sw      $a2,AOW_RELEASE_LO($s0)
accu_ifl_save_end:

    .globl accu_grr_prime, accu_grr_dirty, accu_grr_prime_end
/* VR4300 UM §5.4.8 and Figure 5-18. The tag establishes identity
   and validity. Independent uncached words establish publication. */
accu_grr_prime:
    lui     $t0,0x801b           /* Patched cached address, same slots. */
    ori     $t0,$t0,0x0a10
    lui     $t1,0x2000
    or      $t1,$t0,$t1
    lui     $t2,GRR_DIRTY_HI
    lw      $zero,SIG_PRIME_LO($s0)
    lw      $zero,GRR_TAG_BEFORE($s0)
    lw      $t4,0($t0)
accu_grr_dirty:
    sw      $t2,4($t0)           /* NOP in the clean arms. */
    mfc0    $t7,$28
    mfc0    $t8,$29
    nop
    nop
    cache   0x05,0($t0)
    nop
    nop
    nop
    mfc0    $t5,$28
    mfc0    $v1,$9
    lw      $t3,4($t1)           /* Old backing word even in dirty arm. */
    or      $t3,$t3,$zero
    cache   0x19,0($t0)
    sync
    mfc0    $v0,$9
    cache   0x05,0($t0)
    nop
    nop
    nop
    mfc0    $t6,$28
    mtc0    $t7,$28
    mtc0    $t8,$29
    sw      $v1,SIG_PRIME_LO($s0)
    sw      $v0,SIG_PRIME_HI($s0)
    sw      $t3,SIG_PRIME_WORD($s0)
    sw      $t5,GRR_TAG_BEFORE($s0)
    sw      $t6,GRR_TAG_AFTER($s0)
    sw      $t4,GRR_CACHED($s0)
    addiu   $v0,$v0,24
1:  mfc0    $t0,$9
    subu    $t0,$t0,$v0
    bltz    $t0,1b
     nop
accu_grr_prime_end:

    .globl accu_sre_source_prime, accu_sre_source_prime_end
/* Identical first-page read in the two aligned-source arms. The
   existing clean CPU RAM primer follows this prefix. */
accu_sre_source_prime:
    lw      $zero,SRE_SOURCE_PRIME_WORD($s0)
    lui     $t2,SRE_SOURCE_PRIME_HI
    lw      $t1,SRE_SOURCE_PRIME_LO($t2)
    sw      $t1,SRE_SOURCE_PRIME_WORD($s0)
accu_sre_source_prime_end:
