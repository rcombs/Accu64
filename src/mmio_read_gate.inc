#include "count_phase_gate.inc"

    /* The caller seeds the output start word with the common Count
       origin before every arm. The opening stamp replaces it on return.
       t9 points at the branch following the five selectable NOPs. */
    .macro mmio_read_gate end
    /* Warm the gate and complete body, then select the opening CPU
       clock modulo six without an intervening stack or data access. */
    lw    $v0,0($a2)
    la    $t8,.Lgate\@
    la    $t9,\end
1:  cache 0x14,0($t8)
    addiu $t8,$t8,32
    bne   $t8,$t9,1b
     nop
    sync
    la    $t9,.Lbranch\@
    b     .Lgate\@
     nop
    .p2align 5
.Lgate\@:
    accu_count_phase_jump $v0
    .p2align 5
    nop
    .rept 5
    nop
    .endr
.Lbranch\@:
    b     .Lmmio_open\@
     nop
.Lmmio_open\@:
    .endm
