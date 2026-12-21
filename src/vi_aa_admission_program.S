#include "vi_aa_admission_layout.h"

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
    addiu   $t1,$ra,.Lend-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    .balign 32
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
    .set pop
