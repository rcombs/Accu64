#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    /* The caller seeds the output start word with the common Count
       origin before every arm. The opening stamp replaces it on return.
       t9 points at the branch following the five selectable NOPs. */
    .macro mmio_read_gate end
    /* Warm the gate and complete body, then select the opening CPU
       clock modulo six without an intervening stack or data access. */
    lw    $t1,0($a2)
    la    $t8,.Lgate\@
    la    $t9,\end
1:  cache 0x14,0($t8)
    addiu $t8,$t8,32
    bne   $t8,$t9,1b
     nop
    sync
    b     .Lgate\@
     nop
    .p2align 5
.Lgate\@:
    /* The active audio arm opens after an actual FIFO refill. Other
       arms open after a BANK rise. No other ports are polled in the
       measured producer/consumer sequence. */
    andi  $t0,$a3,8
    bnez  $t0,.Laudio\@
     andi $a3,$a3,7
    sru_refresh_poll
    bnez  $v1,.Lsettle\@
     nop
    b     .Lfailed\@
     nop
.Laudio\@:
    lui   $t0,0xa450
    lw    $t2,4($t0)
    ori   $t3,$zero,2048
.Lprogress\@:
    lw    $t4,4($t0)
    mfc0  $t7,$9
    sltu  $t5,$t4,$t2
    bnez  $t5,.Lsettle\@
     addiu $t3,$t3,-1
    bnez  $t3,.Lprogress\@
     nop
.Lfailed\@:
    /* Return an invalid zero-length interval on a missing edge. */
    sw    $zero,0($a2)
    jr    $ra
     sw   $zero,4($a2)
.Lsettle\@:
    addiu $t7,$t7,128
    la    $t9,.Lbranch\@
.Lwait\@:
    mfc0  $t6,$9
    subu  $t6,$t6,$t7
    bltz  $t6,.Lwait\@
     nop
    accu_count_phase_jump $t1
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
