#include "pi_domain_release_layout.h"
#include "cpu/count_phase_gate.inc"
#include "pi_word_window.inc"

    .set noat
    .set noreorder
    .section .rodata.pi_domain_release,"a",@progbits
    .balign 32
    .globl pdr_gate,pdr_body,pdr_short,pdr_writes,pdr_load

    pi_word_window pdr_gate,PDR_BODY_BYTES,1

    .macro pdr_open
    mfc0    $v1,$9
    nop
    nop
    mfc0    $a3,$9
    nop
    nop
    nop
    nop
    mfc0    $t8,$9
    .endm

pdr_body:
    pdr_open
    .rept PDR_OFFER_WORDS
    ori     $zero,$zero,1       /* One selected slot may become SW. */
    .endr
    .org pdr_body+PDR_LOAD_SLOT
    nop                        /* Aligned cartridge LW or sham. */
    xori    $t1,$t0,PST_SALT
    mfc0    $v0,$9
    nop
    nop
    mfc0    $a1,$9
    nop
    nop
    mfc0    $a2,$9
    jr      $ra
     nop
    .org pdr_body+PDR_BODY_BYTES

pdr_short:
    pdr_open
    .org pdr_short+PDR_SHORT_OFFER
    nop                        /* Same-value RLS store or sham. */
    jr      $ra
     mfc0   $v0,$9
    .org pdr_short+PDR_BODY_BYTES

pdr_writes:
    sw      $v0,32($a2)        /* PI BSD DOM1 RLS. */
    sw      $v0,48($a2)        /* PI BSD DOM2 RLS. */
pdr_load:
    lw      $t0,0($a1)
