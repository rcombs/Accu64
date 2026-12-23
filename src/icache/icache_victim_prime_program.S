#include "icache_victim_prime_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.icache_victim_prime_image,"a",@progbits
    .balign 32
    .globl ivp_image, ivp_offer, ivp_return, ivp_target, ivp_target_end
#include "icache_refill_runner.inc"


    ivp_runner ivp_image,ivp_offer,ivp_return

    .globl ivg_image, ivg_offer, ivg_return
    ivp_runner ivg_image,ivg_offer,ivg_return,0,0,1

    .balign 32
    .globl ivg_reference, ivg_reference_open, ivg_reference_load, ivg_reference_close
ivg_reference:
    /* a0 = output, a1 = the already prepared KSEG1 prime, a3 = raw phase.
       Bracket an independent idle DPC_STATUS load as in ERA1.
       VR4300 UM §6.3.3 describes the half-rate Count. The triplets
       recover both halves without accessing a device during the stamp. */
    li      $t0,IVP_CODE
    addiu   $t1,$t0,IVG_REFERENCE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    lw      $v1,0($a1)
    or      $v1,$v1,$zero
    lui     $a1,0xa410
    addiu   $t9,$t0,.Livg_reference_branch-ivg_reference-IVG_REFERENCE_BYTES
    accu_count_phase_jump
    .rept 5
    nop
    .endr
.Livg_reference_branch:
    b       ivg_reference_open
     nop
ivg_reference_open:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
ivg_reference_load:
    lw      $v0,12($a1)
    or      $a3,$zero,$zero
    nop
    or      $t6,$v0,$zero
    nop
ivg_reference_close:
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    sw      $t0,0($a0)
    sw      $t1,4($a0)
    sw      $t2,8($a0)
    sw      $t3,12($a0)
    sw      $t4,16($a0)
    sw      $t5,20($a0)
    sw      $v0,24($a0)
    sw      $t6,28($a0)
    jr      $ra
     sw     $v1,32($a0)
    .org ivg_reference+IVG_REFERENCE_BYTES

    /* Every entry returns within its requested line. §4.6.3 and
       §11.3.3 describe a complete sequential refill before restart. */
ivp_target:
    jr      $ra
     ori    $v0,$zero,0x1c40
    jr      $ra
     ori    $v0,$zero,0x1c41
    nop
    nop
    jr      $ra
     ori    $v0,$zero,0x1c42
    .org ivp_target+64
ivp_target_end:
    .globl dsc_image, dsc_offer, dsc_return
    ivp_runner dsc_image,dsc_offer,dsc_return,1,DSC_WORKER_EXTRA
    .globl dsc_phase_image, dsc_phase_offer, dsc_phase_return
    ivp_runner dsc_phase_image,dsc_phase_offer,dsc_phase_return,1,DSC_PHASE_EXTRA,1,DSC_PHASE_CODE

    .balign 32
    .globl dsc_gate_image
dsc_gate_image:
    lui     $t9,(DSC_GATE_CODE >> 16)
    ori     $t9,$t9,%lo(DSC_GATE_CODE+(.Ldsc_phase_branch-dsc_gate_image))
    accu_count_phase_jump $at
    .balign 32
    .rept 5
    nop
    .endr
.Ldsc_phase_branch:
    jr      $t8
     nop
    .org dsc_gate_image+DSC_GATE_BYTES

    /* VR4300 User's Manual §§4.6.3, 11.3.3 and Table 11-2:
       a miss fills the addressed line from word 0 before restart.
       Each path executes three marker instructions and a return.
       Both late starts cross before the return or its delay slot. */
    .macro dsc_target name,offset,seed
    .globl \name
\name:
    .org \name+\offset
    ori     $v0,$zero,\seed
    addiu   $v0,$v0,1
    addiu   $v0,$v0,2
    jr      $ra
     nop
    .org \name+64
    .endm

    dsc_target dsc_low,0,0x2d00
    dsc_target dsc_late24,24,0x2d18
    dsc_target dsc_late28,28,0x2d1c
#include "icache_branch_fallthrough_program.inc"
#include "icache_index_restart_program.inc"

    .section .rodata.accu64.after_scopes.final.163.icache_boundary,"a",@progbits
    .balign 32
    .globl ibw_image, ibw_offer, ibw_return
    ivp_runner ibw_image,ibw_offer,ibw_return,1,DSC_PHASE_EXTRA,1,DSC_PHASE_CODE,1

    .globl ibw_load, ibw_dep, ibw_seed, ibw_probe, ibw_jump
ibw_load:
    lw      $t1,IBW_WARM_WORD($a2)
ibw_dep:
    or      $v0,$t1,$zero
ibw_seed:
    or      $v0,$s6,$zero
ibw_probe:
    mfc0    $a3,$9
ibw_jump:
    jr      $ra
     nop
    .set pop
