#include "pi_domain_release_layout.h"
#include "cpu/count_phase_gate.inc"
#include "pi_word_window.inc"

    .set noat
    .set noreorder
    .section .rodata.pi_domain_release,"a",@progbits
    .balign 32
    .globl pdr_gate,pdr_body,pdr_short,pdr_writes,pdr_load
    .globl pdh_body,pdh_imem_target,pdh_tap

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

    .macro pdh_target
    mfc0    $v0,$9
    nop
    mfc0    $a1,$9
    lw      $t9,32($a2)         /* Return the posted RLS value via a dependent read. */
    xor     $t1,$t1,$t9         /* SYNC is a NOP on VR4300 (UM p. 524). */
    mfc0    $a2,$9
    jr      $ra
     nop
    .endm

    .balign 32
pdh_body:
    /* Keep the PDR1 3/5 opening stamps at the same offsets. All
       target selection and sentinel work finishes before the offer. */
    mfc0    $v1,$9
    lui     $t9,(PST_CODE+PST_BODY_OFFSET+PDH_TARGET)>>16
    ori     $t9,$t9,(PST_CODE+PST_BODY_OFFSET+PDH_TARGET)&0xffff
    mfc0    $a3,$9
    xori    $t1,$t0,PST_SALT
    nop
    nop
    nop
    mfc0    $t8,$9
    .rept (PDH_JUMP / 4 - PDR_PREFIX_WORDS)
    ori     $zero,$zero,1       /* One selected slot may become SW. */
    .endr
    .org pdh_body+PDH_JUMP
    jr      $t9                 /* VR4300 UM §4.2, branch delay slot. */
     nop
    .org pdh_body+PDH_STRAIGHT
    pdh_target
    .org pdh_body+PDH_TARGET
    pdh_target
    .org pdh_body+PDR_BODY_BYTES

pdh_imem_target:
    lui     $t9,(PST_IMEM+PDH_TARGET)>>16
    ori     $t9,$t9,(PST_IMEM+PDH_TARGET)&0xffff
pdh_tap:
    mfc0    $v0,$9
