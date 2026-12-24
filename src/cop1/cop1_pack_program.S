/* Each iteration packs four floats. The two bodies differ only in the order
 * of their sixteen COP1 instructions. Register assignments and the integer
 * packing/store tail are identical. Stack accesses stay outside the window. */
    .set noreorder
    .set noat
#include "cop1_pack_words.inc"
#include "cpu/count_phase_gate.inc"
    .section .text.accu_cop1_pack,"ax",@progbits

    .macro pack name, spaced
    .balign 32
    .global \name
    .globl \name\()_body, \name\()_end
    .ent \name
\name:
    move      $v0,$ra
    lw        $v1,28($a2)      /* Count origin, read before cache preparation. */
    la        $t0,.Lprepare\@
    la        $t1,.Lreturn\@
1:  cache     0x14,0($t0)      /* Warm the I-cache before preparing D tags. */
    addiu     $t0,$t0,32
    sltu      $t2,$t1,$t0
    beqz      $t2,1b
     nop
    .balign 32
.Lprepare\@:
    jal       accu_cop1_prepare_access
     nop
    lui       $t0,0x4780         /* 65536.0f */
    ctc1      $zero,$31
    mtc1      $t0,$f16
    la        $t9,.Lphase_branch\@
    accu_count_phase_jump $v1
    .balign 32
    .rept 5
    nop
    .endr
.Lphase_branch\@:
    b         .Lstart\@
     nop
    .balign 32
.Lstart\@:
    mfc0      $at,$9
    addiu     $a3,$a0,1024
    li        $t6,64
    mfc0      $a1,$9
    lui       $t7,0xffff
    nop
    nop
    nop
    mfc0      $t8,$9
    nop
    nop
    nop
\name\()_body:
    pack_rows \spaced
\name\()_end:
    sync
    mfc0      $t4,$9
    nop
    nop
    mfc0      $t0,$9
    nop
    nop
    mfc0      $t1,$9
    cfc1      $v1,$31
    nop
    sw        $v1,0($a2)
    sw        $at,4($a2)
    sw        $a1,8($a2)
    sw        $t8,12($a2)
    sw        $t4,16($a2)
    sw        $t0,20($a2)
    sw        $t1,24($a2)
.Lreturn\@:
    jr        $v0
     subu     $v0,$t4,$t8
    .end \name
    .endm

    pack accu_pack_tight,0
    pack accu_pack_spaced,1
