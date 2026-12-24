#include "vi_aa_row_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.vi_aa_admission_image,"a",@progbits
    .balign 32
    .globl accu_vi_aa_admission_image
accu_vi_aa_admission_image:
    move    $t7,$a3
    move    $a3,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,.Lwarm-1b
vaa_warm_end:
    addiu   $t1,$ra,.Lend-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    .balign 32
    .globl vaa_warm_entry
vaa_warm_entry:
.Lwarm:
    lui     $v0,0xa440
    mfc0    $v1,$9
    li      $t8,2000000
    addu    $v1,$v1,$t8
    li      $t3,VAA_BEAM-4
    bal     .Ledge_start
     li     $t6,VAA_BEAM-2

    /* Repeat the same page setup from the preceding halfline. The live
       record is already cached at indices disjoint from all four victims. */
    lui     $t8,0x2000
    or      $t8,$t8,$a1
    mfc0    $t0,$9
    lw      $t1,VAA_PRIME_DISP($t8)
    mfc0    $t2,$9
    sw      $t0,VAA_PRIME_LO($a0)
    sw      $t1,VAA_PRIME_VALUE($a0)
    sw      $t2,VAA_PRIME_HI($a0)
    bnez    $t7,.Lcompare
     li     $t3,VAA_BEAM-2
    bal     .Ledge_start
     li     $t6,VAA_BEAM
    b       .Lgate_setup
     nop

.Ledge_start:
    move    $t4,$zero
.Ledge:
    mfc0    $t0,$9
    lw      $t1,16($v0)
    mfc0    $t2,$9
    andi    $t1,$t1,0x3ff
    beq     $t1,$t3,.Lprevious
     nop
    bne     $t1,$t6,.Lnoedge
     nop
    bnez    $t4,.Ledge_found
     nop
.Lnoedge:
    subu    $t5,$t2,$v1
    bltz    $t5,.Ledge
     nop
    jr      $a3
     li     $v0,1
.Lprevious:
    b       .Lnoedge
     move   $t4,$t0
.Ledge_found:
    jr      $ra
     nop

/* The preceding CPU prime already finished while VI was on line 198.
 * Use the interrupt compare for the demanded line. Bracket Cause with
 * Count and retain the last clear sample in a register. */
.Lcompare:
    li      $t6,VAA_BEAM
    sw      $t6,12($v0)
    sw      $zero,16($v0)
    sync
.Lcompare_clear:
    mfc0    $t0,$9
    mfc0    $t1,$13
    subu    $t5,$t0,$v1
    bgez    $t5,.Lcompare_timeout
     andi   $t5,$t1,0x400
    bnez    $t5,.Lcompare_clear
     move   $t4,$t0
.Lcompare_poll:
vaa_compare_poll:
    .rept 4
    mfc0    $t0,$9
    mfc0    $t1,$13
    mfc0    $t2,$9
    andi    $t5,$t1,0x400
    bnez    $t5,.Lgate_setup
     nop
    move    $t4,$t0
    .endr
    subu    $t5,$t2,$v1
    bltz    $t5,.Lcompare_poll
     nop
.Lcompare_timeout:
    jr      $a3
     li     $v0,1

.Lgate_setup:
    mthi    $t4
    mtlo    $t2
    subu    $t0,$t2,$t4
    srl     $t0,$t0,1
    addu    $t4,$t4,$t0
    addu    $t4,$t4,$a2
    li      $t0,0x5a
    move    $t1,$t0
    move    $t2,$t0
    move    $t3,$t0
.Lgate:
    mfc0    $a2,$9
    subu    $a2,$a2,$t4
    bltz    $a2,.Lgate
     nop

    /* VR4300 User's Manual §§4.6.6–7 and 11.3.2.
       The first stamp precedes the access. The second follows its cache
       interlock. There is no same-word load or SYNC inside a store cut. */
    .macro demand n, value, open, close
    .balign 16
.Lopen\n:
    mfc0    \open,$9
.Lrequest\n:
    sb      \value,(\n*16)($a1)
    mfc0    \close,$9
    nop
    .endm
    demand 0,$t0,$t4,$t8
    demand 1,$t1,$t5,$t9
    demand 2,$t2,$t6,$v0
    demand 3,$t3,$t7,$v1

    /* All first/last and per-demand evidence stays in registers until
       after the last demand, including for the single-access image. */
    sw      $t4,VAA_OPEN+0($a0)
    sw      $t5,VAA_OPEN+4($a0)
    sw      $t6,VAA_OPEN+8($a0)
    sw      $t7,VAA_OPEN+12($a0)
    sw      $t8,VAA_CLOSE+0($a0)
    sw      $t9,VAA_CLOSE+4($a0)
    sw      $v0,VAA_CLOSE+8($a0)
    sw      $v1,VAA_CLOSE+12($a0)
    sw      $t0,VAA_VALUE+0($a0)
    sw      $t1,VAA_VALUE+4($a0)
    sw      $t2,VAA_VALUE+8($a0)
    sw      $t3,VAA_VALUE+12($a0)
    mfhi    $t4
    mflo    $t5
    sw      $t4,VAA_EDGE_LO($a0)
    sw      $t5,VAA_EDGE_HI($a0)
    lui     $v0,0xa440
    mfc0    $t0,$9
    lw      $t1,16($v0)
    mfc0    $t2,$9
    sw      $t0,VAA_RETURN_LO($a0)
    sw      $t1,VAA_RETURN_VI($a0)
    sw      $t2,VAA_RETURN_HI($a0)
    jr      $a3
     move   $v0,$zero

    .balign 32
.Lend:
    .org accu_vi_aa_admission_image+VAA_CODE_BYTES
    .globl accu_vi_aa_admission_offsets
accu_vi_aa_admission_offsets:
    .word .Lrequest0-accu_vi_aa_admission_image
    .word .Lrequest1-accu_vi_aa_admission_image
    .word .Lrequest2-accu_vi_aa_admission_image
    .word .Lrequest3-accu_vi_aa_admission_image
    .balign 32
    .globl vaa_warm_end, vaa_end, vaa_compare_poll, vaa_precise_poll, vaw_poll, vaw_alias, vaw_load, vaw_end
    .set vaa_end,.Lend

vaw_gate:
    /* Use the same VI compare bracket and same-page prime as VAA1.
       Keep RI offers outside the LW pair and warm all input lines
       before capturing the edge. */
    sw      $t4,VAA_EDGE_LO($a0)
    sw      $t2,VAA_EDGE_HI($a0)
    /* Schedule the first cycle in the requested DPC phase at or
       after the early edge plus the requested age. With a six-clock
       edge bracket, each realized opening contains that beam age. */
    addu    $a2,$a2,$t4
    addiu   $t5,$a2,-94
.Lvaw_ri_wait:
    mfc0    $t6,$9
    subu    $t6,$t6,$t5
    bltz    $t6,.Lvaw_ri_wait
     nop
    lui     $t8,0xa470
    mfc0    $t0,$9
    lw      $t1,16($t8)
    mfc0    $t3,$9
    sw      $t0,VAW_RI_BEFORE($a0)
    sw      $t1,VAW_RI_BEFORE+4($a0)
    sw      $t3,VAW_RI_BEFORE+8($a0)
vaw_alias:
    lui     $t0,0x2000
    or      $a1,$a1,$t0
    move    $v0,$a3
    lw      $a3,VAW_PHASE($a0)
    lw      $v1,VAW_ORIGIN($a0)
    bal     3f
     nop
3:  addiu   $t9,$ra,.Lvaw_pad-3b+20
    accu_count_phase_jump $v1
.Lvaw_pad:
    .space 20,0
    b       .Lvaw_aligned
     nop
.Lvaw_aligned:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    addiu   $a2,$a2,-7
    nop
    nop
.Lvaw_wait:
    mfc0    $t8,$9
    nop
    nop
    subu    $t8,$t8,$a2
    bltz    $t8,.Lvaw_wait
     nop
.Lvaw_open:
    /* Resolve both timestamp halves. The dependency keeps the close
       behind the uncached LW (VR4300 UM §§4.6.7, 6.3.3 and 12.5.4). */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
vaw_load:
    lw      $t3,0($a1)
    or      $t3,$t3,$zero
    mfc0    $t4,$9
    .globl vaw_close_redirect
vaw_close_redirect:
    nop
    nop
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9

    sw      $t0,VAW_OPEN($a0)
    sw      $t1,VAW_OPEN+4($a0)
    sw      $t2,VAW_OPEN+8($a0)
    sw      $t4,VAW_CLOSE($a0)
    sw      $t5,VAW_CLOSE+4($a0)
    sw      $t6,VAW_CLOSE+8($a0)
    sw      $t3,VAA_VALUE($a0)
    lui     $t8,0xa470
    mfc0    $t0,$9
    lw      $t1,16($t8)
    mfc0    $t2,$9
    sw      $t0,VAW_RI_AFTER($a0)
    sw      $t1,VAW_RI_AFTER+4($a0)
    sw      $t2,VAW_RI_AFTER+8($a0)
    lui     $t8,0xa440
    mfc0    $t0,$9
    lw      $t1,16($t8)
    mfc0    $t2,$9
    sw      $t0,VAA_RETURN_LO($a0)
    sw      $t1,VAA_RETURN_VI($a0)
    sw      $t2,VAA_RETURN_HI($a0)
    move    $t0,$v0
    jr      $t0
     move   $v0,$zero

    .macro vaa_tight_edge name,gate
\name:
    /* Cause was clear on the preceding line. Subsequent polls are
       six CPU clocks apart. The Count read after the taken branch
       is four clocks after the first positive poll. */
    ori     $t6,$zero,8192
.Lvaa_compare\@:
    mfc0    $t1,$13
    andi    $t5,$t1,0x400
    bnez    $t5,.Lvaa_edge\@
     addiu  $t6,$t6,-1
    bnez    $t6,.Lvaa_compare\@
     nop
    jr      $a3
     li     $v0,1
.Lvaa_edge\@:
    mfc0    $t2,$9
    addiu   $t2,$t2,-2
    b       \gate
     addiu  $t4,$t2,-3
    .endm
    vaa_tight_edge vaw_poll,vaw_gate
    vaa_tight_edge vaa_precise_poll,.Lvaa_exact
.Lvaa_exact:
    /* Reach the original opening MFC0 exactly age + 2 Count after
       the first positive Cause sample. The branch and its delay
       slot add two CPU clocks per remaining Count. */
    mthi    $t4
    mtlo    $t2
    li      $t0,0x5a
    move    $t1,$t0
    move    $t2,$t0
    move    $t3,$t0
    addiu   $a2,$a2,-9
.Lvaa_dwell:
    bnez    $a2,.Lvaa_dwell
     addiu  $a2,$a2,-1
    /* Keep the full wait even in CPU clocks so either starting
       half of Count produces the same offset. */
    nop
    nop
    b       .Lopen0
     nop
    .balign 32
vaw_end:

    .globl vrd_start, vrd_prime_load, vrd_end
vrd_start:
    /* Only the row and expanded horizontal profiles enter here.
       Bring the compare forward one line at a time, with the same
       demand PC and interrupt polling grid as VAW1. */
    lui     $v0,0xa440
    mfc0    $v1,$9
    li      $t8,2000000
    addu    $v1,$v1,$t8
    li      $t3,VAA_BEAM-6
    bal     .Ledge_start
     li     $t6,VAA_BEAM-4
    bal     .Lvrd_compare
     li     $t6,VAA_BEAM-2
    lw      $t0,VRD_LATE($a0)
    bnez    $t0,.Lvrd_demand_edge
     nop
    bal     .Lvrd_prime
     nop
.Lvrd_demand_edge:
    lui     $v0,0xa440
    bal     .Lvrd_compare
     li     $t6,VAA_BEAM
    lw      $t0,VRD_LATE($a0)
    .globl vrd_early_exit
vrd_early_exit:
    beqz    $t0,vaw_gate
     nop
    bal     .Lvrd_prime
     nop
    lw      $t4,VRD_PRIME_EDGE($a0)
    lw      $t2,VRD_PRIME_EDGE+4($a0)
    b       vaw_gate
     nop

.Lvrd_compare:
    sw      $t6,12($v0)
    sw      $zero,16($v0)
    sync
    ori     $t6,$zero,8192
.Lvrd_clear:
    mfc0    $t1,$13
    andi    $t5,$t1,0x400
    beqz    $t5,.Lvrd_edge
     addiu  $t6,$t6,-1
    bnez    $t6,.Lvrd_clear
     nop
    jr      $a3
     li     $v0,1
.Lvrd_edge:
    /* After a clear sample, the Cause reads are six clocks apart.
       The first Count on the taken path is four clocks later. */
    mfc0    $t1,$13
    andi    $t5,$t1,0x400
    bnez    $t5,.Lvrd_edge_found
     addiu  $t6,$t6,-1
    bnez    $t6,.Lvrd_edge
     nop
    jr      $a3
     li     $v0,1
.Lvrd_edge_found:
    mfc0    $t2,$9
    addiu   $t2,$t2,-2
    jr      $ra
     addiu  $t4,$t2,-3

.Lvrd_prime:
    sw      $t4,VRD_PRIME_EDGE($a0)
    sw      $t2,VRD_PRIME_EDGE+4($a0)
    addiu   $t5,$t4,VRD_PRIME_AGE
    lui     $t8,0xa470
    mfc0    $t0,$9
    lw      $t1,16($t8)
    mfc0    $t3,$9
    sw      $t0,VRD_PRIME_RI($a0)
    sw      $t1,VRD_PRIME_RI+4($a0)
    sw      $t3,VRD_PRIME_RI+8($a0)
    lui     $t8,0x2000
    or      $t8,$t8,$a1
    move    $v0,$a3
    move    $a3,$zero
    lw      $v1,VAW_ORIGIN($a0)
    mthi    $ra
    bal     1f
     nop
1:  addiu   $t9,$ra,.Lvrd_pad-1b+20
    accu_count_phase_jump $v1
.Lvrd_pad:
    .space 20,0
    b       .Lvrd_aligned
     nop
.Lvrd_aligned:
    /* Match the VAW1 gate's phase-to-open runway. The prime uses
       phase zero for both physical placements and both RI banks. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t6,$9
    addiu   $t5,$t5,-7
    nop
    nop
.Lvrd_prime_wait:
    mfc0    $t7,$9
    nop
    nop
    subu    $t7,$t7,$t5
    bltz    $t7,.Lvrd_prime_wait
     nop
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t6,$9
vrd_prime_load:
    lw      $t3,VAA_PRIME_DISP($t8)
    or      $t3,$t3,$zero
    mfc0    $t7,$9
    sw      $t0,VRD_PRIME_OPEN($a0)
    sw      $t1,VRD_PRIME_OPEN+4($a0)
    sw      $t6,VRD_PRIME_OPEN+8($a0)
    sw      $t6,VAA_PRIME_LO($a0)
    sw      $t3,VAA_PRIME_VALUE($a0)
    sw      $t7,VAA_PRIME_HI($a0)
    mfhi    $t8
    jr      $t8
     move   $a3,$v0

    .balign 32
vrd_end:
#include "vi_aa_bend_program.inc"
    .set pop
