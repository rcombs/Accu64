#include "icache_refill_signal_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rsp/rsp_posted_signal_layout.h"
#include "icache_refill_runner.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.icache_refill_signal_image,"a",@progbits
    .balign 32
    .globl isw_image, isw_offer, isw_return, isw_store, isw_inert, isw_sham
    .globl isw_marker
    ivp_runner isw_image,isw_offer,isw_return,1,ISW_EXTRA,1,DSC_PHASE_CODE,0,1,ISW_TAIL

isw_store:
    sw      $t9,16($a3)
isw_inert:
    sw      $zero,16($a3)
isw_sham:
    or      $zero,$t9,$zero
isw_marker:
    xori    $v0,$v0,0x65b1
    .set pop
