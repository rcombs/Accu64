#include "sp_word_consumers_layout.h"

    .set noreorder
    .set noat
    .section .rodata.sp_word_consumers,"a",@progbits
    .balign 32
    .globl mwc_bodies
mwc_bodies:
    /* Each image replaces one issue slot. The successor is independent
       even for COP1: the GPR load uses v0 (2), COP1 uses f12, and the
       immediate successor writes t6 (14). Result extraction follows
       the Count bracket in the runner, outside this issue schedule. */
    .macro word_load op,destination,offset
.Lbody\@:
    .ifc \op,sham
    nop
    .else
    \op    \destination,\offset($a1)
    .endif
    ori    $t6,$zero,MWC_MARK
    .rept 9
    nop
    .endr
    jr     $ra
     nop
    .org .Lbody\@ + MWC_BODY_BYTES
    .endm

    word_load sham,$v0,0
    word_load lw,$v0,0
    word_load lwu,$v0,0
    word_load lwl,$v0,0
    word_load lwl,$v0,1
    word_load lwr,$v0,3
    word_load lwr,$v0,2
    word_load lwc1,$f12,0
