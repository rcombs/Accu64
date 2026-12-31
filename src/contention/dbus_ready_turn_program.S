#include "dbus_ready_turn_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.dbus_ready_turn_rsp,"a",@progbits
    .balign 4
    .globl drt_rsp, drt_offer, drt_tap, drt_break, drt_end
    .globl drt_offers, drt_taps, drt_tap_store, drt_tap_delay, drt_full, drt_next_load, drt_next_set, drt_cpu_end

drt_rsp:
    /* The target words are read before the offer. The same NOP
       runway ends at the same MTC0 PC in every resident arm. */
    lw      $8,DRT_PRE_TARGET($zero)
    lw      $9,DRT_POST_TARGET($zero)
    lw      $12,DRT_TAIL_TARGET($zero)
    lw      $10,DRT_ARG($zero)
    jr      $8
     nop
    .rept DRT_PRE_SLOTS
    nop
    .endr
drt_offer:
    nop
    jr      $9
     nop
    .rept DRT_POST_SLOTS
    nop
    .endr
drt_tap:
    or      $11,$zero,$zero
drt_tap_store:
    sw      $11,DBR_RESULT($zero)
    jr      $12
drt_tap_delay:
     nop
    .rept DRT_TAIL_SLOTS
    nop
    .endr
drt_break:
    break   0
     nop
drt_end:
drt_offers:
    nop
    mtc0    $10,$2
    mtc0    $10,$3
    mtc0    $10,$9
    break   0
drt_taps:
    or      $11,$zero,$zero
    lw      $11,DBR_DMA_LOCAL($zero)
    mfc0    $11,$6
    mfc0    $11,$9
    mfc0    $11,$3
    mtc0    $10,$3
    mfc0    $11,$1
drt_full:
    mfc0    $11,$5
drt_next_load:
    lw      $13,DRT_NEXT_LOCAL($zero)
    lw      $14,DRT_NEXT_DRAM($zero)
drt_next_set:
    mtc0    $13,$0
    mtc0    $14,$1
drt_cpu_end:
    lui     $a1,0xa410
    sw      $s3,4($a1)

    .set pop
