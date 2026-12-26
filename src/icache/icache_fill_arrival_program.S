/* Compare a demand refill and CACHE Fill I of the same B line. */
#include "icache_demand_locality_layout.h"
#define IDR_LOCALITY_PROFILE
#define IDR_CLOSED_PROFILE
#define IDR_SINGLE_PROFILE
#define IDR_ROW_PRIME_PROFILE
#define IDR_COMPARE_PROFILE
#define IDR_ARRIVAL_PROFILE
#define IDR_FILL_ARRIVAL_PROFILE
#define idr_runner icl_fill_arrival_runner
#define idr_open icl_fill_arrival_open
#define idr_pair icl_fill_arrival_pair
#define idr_close icl_fill_arrival_close
#undef IDR_RUNNER_BYTES
#define IDR_RUNNER_BYTES ICL_ARRIVAL_RUNNER_BYTES
#include "icache_demand_repeat_program.S"

    .set push
    .set noreorder
    .section .rodata.accu64.after_scopes.final.109.icache_arrival_line,"a",@progbits
    .balign 32
    .globl icl_b_first_image, icl_fill_slots, icl_fill_sham_slots
icl_b_first_image:
    /* Keep both Count samples above the original low-word results. */
    mfc0   $v1,$9
    mfc0   $t5,$9
    dsll32 $v1,$v1,0
    dsll32 $t5,$t5,0
    or     $v0,$v0,$t5
    jr     $ra
     ori   $v1,$v1,1
    .org icl_b_first_image + IDR_HELPER_BYTES
icl_fill_slots:
    /* VR4300 manual §§11.3.3 and 11.4. Read the same 32-byte I-cache
       line through CACHE, then publish the regular B result word. */
    cache 0x14,0($a1)
    ori   $v1,$zero,1
icl_fill_sham_slots:
    nop
    ori   $v1,$zero,1

    /* VR4300 manual §3.2.1. A resident loop adds whole three-clock
       periods before B's request. The live loop and return occupy one
       instruction line. The warm and sham arms check its cadence. */
    .macro a_lead label,clocks
    .balign IDR_LINE
    .globl \label
\label:
    addiu $t5,$zero,((\clocks - 3) / 3)
    nop
    nop
1:  addiu $t5,$t5,-1
    bnez  $t5,1b
     nop
    jr    $ra
     addiu $v0,$v0,1
    .org \label + IDR_HELPER_BYTES
    .endm

    a_lead icl_a_lead60,60
    a_lead icl_a_lead63,63
    a_lead icl_a_lead66,66
    a_lead icl_a_lead102,102
    a_lead icl_a_lead105,105
    a_lead icl_a_lead108,108
    .set pop
