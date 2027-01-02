#include "sp_return_lsu_followers_layout.h"

    /* Six words at the original PSR1 caller return PC. All variants
       leave v0/v1 with the checked payload, and a3/s1 with check deltas.
       VR4300 UM §4.6.5 describes the dependency for the immediate XOR. */
    .macro lsf_pair first_load, second_load
    .if \first_load
    lw    $v0,4($a1)
    .else
    addu  $v0,$t5,$zero
    .endif
    .if \second_load
    lw    $v1,0($a1)
    .else
    addu  $v1,$t4,$zero
    .endif
    xor   $a3,$v0,$t5
    xor   $s1,$v1,$t4
    nop
    nop
    .endm

    .macro lsf_xor first, expected, dependent
    lw    $v0,\first($a1)
    .if \dependent
    xor   $s1,$v0,\expected
    .else
    xor   $s1,$t5,$t5
    .endif
    xor   $a3,$v0,\expected
    addu  $v0,$t5,$zero
    addu  $v1,$t4,$zero
    nop
    .endm

    .macro lsf_second_word first, expected
    lw    $v0,\first($a1)
    lw    $v1,LSF_OTHER_SECOND($a1)
    xor   $a3,$v0,\expected
    xor   $s1,$v1,$t5
    addu  $v0,$t5,$zero
    addu  $v1,$t4,$zero
    .endm

    .macro lsf_store first, expected, active
    lw    $v0,\first($a1)
    .if \active
    sw    $t4,LSF_WRITEBACK($a1)
    .else
    xor   $s1,$t5,$t5
    .endif
    xor   $a3,$v0,\expected
    xor   $s1,$t4,$t4
    addu  $v0,$t5,$zero
    addu  $v1,$t4,$zero
    .endm

    .globl lsf_reloads
lsf_reloads:
    lsf_pair 1,1
    lsf_pair 1,0
    lsf_pair 0,1
    lsf_pair 0,0
    lsf_xor 4,$t5,0
    lsf_xor 4,$t5,1
    lsf_second_word 4,$t5
    lsf_store 4,$t5,0
    lsf_store 4,$t5,1
    lsf_xor LSF_OTHER_FIRST,$t4,0
    lsf_xor LSF_OTHER_FIRST,$t4,1
    lsf_second_word LSF_OTHER_FIRST,$t4
    lsf_store LSF_OTHER_FIRST,$t4,0
    lsf_store LSF_OTHER_FIRST,$t4,1
