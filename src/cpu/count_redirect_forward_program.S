#include "count_redirect_forward_layout.h"
#include "count_phase_gate.inc"
#include "sp_target_dependency_layout.h"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.count_redirect_forward,"a",@progbits
    .balign 32
    .globl crf_runner, crf_runner_end, crf_origin_body, crf_origin_end
    .globl crf_target_body, crf_target_end, crf_first_copy, crf_gap_copy

    .macro crf_tags offset
    li      $t9,CRF_TARGET
    cache   4,0($t9)
    nop
    nop
    nop
    mfc0    $t0,$28
    cache   4,32($t9)
    nop
    nop
    nop
    mfc0    $t1,$28
    sw      $t0,\offset($a0)
    sw      $t1,\offset+4($a0)
    .endm

crf_runner:
    /* a0 record, a1 target PC, a2 the cached or halted-IMEM origin. */
    li      $t9,CRF_RUNNER
    addiu   $t1,$t9,crf_runner_end-crf_runner
1:  cache   0x14,0($t9)
    addiu   $t9,$t9,32
    bne     $t9,$t1,1b
     nop
    li      $t9,CRF_ORIGIN
    cache   0x14,0($t9)
    .globl sts_extra_warm_slot
sts_extra_warm_slot:
    nop
    li      $t9,CRF_TARGET
    cache   0x14,0($t9)
    cache   0x14,32($t9)
    lw      $t0,CRF_FILL($a0)
    cache   0x14,32($t0)
    sync

    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,CRF_TAGLO($a0)
    sw      $t1,CRF_TAGHI($a0)
    crf_tags CRF_PRE_TAG

    /* Match the enabled BANK opening after filling and taking tags.
       No memory or device observation until the closing stamps. */
    sru_refresh_poll
    sw      $v0,CRF_EDGE_LO($a0)
    sw      $t7,CRF_EDGE_HI($a0)
    sw      $v1,CRF_EDGE_VALID($a0)
    addiu   $t7,$t7,CRF_BANK_AGE
2:  mfc0    $t0,$9
    subu    $t0,$t0,$t7
    bltz    $t0,2b
     nop
    lw      $a3,CRF_PHASE($a0)
    lw      $t5,CRF_CPU_ORIGIN($a0)
    li      $v0,CRF_FINISH
    li      $v1,CRF_SENTINEL
    lui     $t9,CRF_RUNNER>>16
    ori     $t9,$t9,(CRF_RUNNER&0xffff)+(.Lphase_end-crf_runner)
    accu_count_phase_jump $t5
    .space  20,0
.Lphase_end:
    b       .Lopen
     nop

    .balign 32
.Lopen:
    /* VR4300 UM §6.3.3. Triplets with 3/5 and 3/3 clock spacings
       resolve both halves without resetting the free-running Count. */
    mfc0    $t0,$9
    .globl sts_address_slot
sts_address_slot:
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    jr      $a2
     nop

    .org crf_runner+(CRF_FINISH-CRF_RUNNER)
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    sw      $t0,CRF_CLOCKS($a0)
    sw      $t1,CRF_CLOCKS+4($a0)
    sw      $t2,CRF_CLOCKS+8($a0)
    sw      $t5,CRF_CLOCKS+12($a0)
    sw      $t6,CRF_CLOCKS+16($a0)
    sw      $t7,CRF_CLOCKS+20($a0)
    sw      $t3,CRF_SLOT($a0)
    sw      $t4,CRF_FIRST($a0)
    sw      $t8,CRF_GAP($a0)
    sw      $k0,CRF_LATE($a0)
    sw      $k1,CRF_TARGET_CLOCK($a0)
    crf_tags CRF_POST_TAG
    lw      $t0,CRF_TAGLO($a0)
    lw      $t1,CRF_TAGHI($a0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ori     $t0,$zero,1
    jr      $ra
     sw     $t0,CRF_DONE($a0)
    .balign 32
crf_runner_end:

crf_origin_body:
    jr      $a1
     mfc0   $t3,$9
crf_origin_end:

crf_target_body:
    .space CRF_LANDING,0
    or      $t4,$v1,$zero
    or      $t8,$v1,$zero
    mfc0    $k1,$9
    or      $k0,$t3,$zero
    jr      $v0
     nop
crf_target_end:
crf_first_copy:
    or      $t4,$t3,$zero
crf_gap_copy:
    or      $t8,$t3,$zero
    .globl std_swap_copy, std_add_copy, std_overwrite
std_swap_copy:
    or      $t4,$zero,$t3
std_add_copy:
    addiu   $t4,$t3,0
std_overwrite:
    addiu   $t3,$zero,STD_OVERWRITE_WORD
    .globl sts_address, sts_store, sts_imem_store, sts_warm_previous, sts_xor_copy
sts_address:
    lui     $k0,STS_DMEM>>16
sts_store:
    sw      $v1,STS_DMEM&0xffff($k0)
sts_imem_store:
    sw      $v1,STS_IMEM&0xffff($k0)
sts_warm_previous:
    cache   0x14,-32($t9)
sts_xor_copy:
    xor     $t4,$t3,$v1
    .set pop
