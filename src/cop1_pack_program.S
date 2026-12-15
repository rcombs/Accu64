/* Each iteration packs four floats. The two bodies differ only in the order
 * of their sixteen COP1 instructions. Register assignments and the integer
 * packing/store tail are identical. Stack accesses stay outside the window. */
    .set noreorder
#include "cop1_pack_words.inc"
    .section .text.accu_cop1_pack,"ax",@progbits

    .macro convert offset, input, scaled, word
    lwc1      \input,\offset($a0)
    mul.s     \scaled,\input,$f16
    trunc.w.s \input,\scaled
    mfc1      \word,\input
    .endm

    .macro pack name, spaced
    .balign 32
    .global \name
    .globl \name\()_body, \name\()_end
    .ent \name
\name:
    move      $t9,$ra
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
    addiu     $a3,$a0,1024
    lui       $t0,0x4780         /* 65536.0f */
    ctc1      $zero,$31
    mtc1      $t0,$f16
    lui       $t7,0xffff
    li        $t6,64
    b         .Lstart\@
     nop
    .balign 32
.Lstart\@:
    mfc0      $t8,$9
    nop
    nop
    nop
\name\()_body:
2:
    .if \spaced
    lwc1      $f0,0($a0)
    lwc1      $f1,4($a0)
    lwc1      $f2,8($a0)
    lwc1      $f3,12($a0)
    mul.s     $f8,$f0,$f16
    mul.s     $f9,$f1,$f16
    mul.s     $f10,$f2,$f16
    mul.s     $f11,$f3,$f16
    trunc.w.s $f0,$f8
    trunc.w.s $f1,$f9
    trunc.w.s $f2,$f10
    trunc.w.s $f3,$f11
    mfc1      $t0,$f0
    mfc1      $t1,$f1
    mfc1      $t2,$f2
    mfc1      $t3,$f3
    .else
    convert   0,$f0,$f8,$t0
    convert   4,$f1,$f9,$t1
    convert   8,$f2,$f10,$t2
    convert   12,$f3,$f11,$t3
    .endif
    pack_fixed_words
    addiu     $a0,$a0,16
    addiu     $t6,$t6,-1
    bnez      $t6,2b
     addiu    $a3,$a3,16
\name\()_end:
    sync
    mfc0      $t4,$9
    nop
    nop
    cfc1      $v1,$31
    nop
    sw        $v1,0($a2)
.Lreturn\@:
    jr        $t9
     subu     $v0,$t4,$t8
    .end \name
    .endm

    pack accu_pack_tight,0
    pack accu_pack_spaced,1
