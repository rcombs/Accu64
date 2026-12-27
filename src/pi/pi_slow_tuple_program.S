#include "pi_slow_tuple_layout.h"
#include "cpu/count_phase_gate.inc"
#include "pi_word_window.inc"

    .set noat
    .set noreorder
    .section .rodata.pi_slow_tuple,"a",@progbits
    .balign 32
    .globl pst_gate,pst_gate_end,pst_body,pst_post,pst_load

    pi_word_window pst_gate,PST_BODY_BYTES
pst_gate_end:
pst_body:
    /* CPU instructions, including when copied into halted SP IMEM.
       The load and the dependent successor stay at the same offsets. */
    mfc0    $v1,$9
    nop                         /* NOP or unchanged Domain 1 RLS store. */
    nop                         /* NOP or aligned uncached cartridge LW. */
    xori    $t1,$t0,PST_SALT
    mfc0    $t8,$9
    jr      $ra
     nop
    nop

pst_post:
    sw      $v0,32($a2)
pst_load:
    lw      $t0,0($a1)
