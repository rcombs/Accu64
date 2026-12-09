#include "ifetch_demand.inc"

    .section .text.accu_ifetch_measure,"ax",@progbits
    .set noreorder
    .set noat
    .balign 32
    .globl accu_ifetch_measure, accu_ifetch_count_start, accu_ifetch_measure_end
    .ent accu_ifetch_measure
accu_ifetch_measure:
    accu_ifetch_prime
    .balign 32
accu_ifetch_count_start:
    accu_ifetch_count_body
accu_ifetch_measure_end:
    .end accu_ifetch_measure
