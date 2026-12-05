#include "badvaddr.h"

    .section .text.accu_badvaddr_program,"ax",@progbits
    .set noreorder
    .set noat

    .macro entry name
    .globl accu_badva_\name, accu_badva_site_\name
    .ent accu_badva_\name
accu_badva_\name:
    .endm

    entry seed
    lui $t0,(ACCU_BADVADDR_SEED >> 16)
    ori $t0,$t0,(ACCU_BADVADDR_SEED & 0xffff)
accu_badva_site_seed:
    lw  $v0,0($t0)
    jr  $ra
     nop
    .end accu_badva_seed

    entry break
accu_badva_site_break:
    break 0
    jr  $ra
     nop
    .end accu_badva_break

    entry watch
accu_badva_site_watch:
    sw  $a1,0($a0)
    jr  $ra
     nop
    .end accu_badva_watch
