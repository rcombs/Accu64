    .macro pack_first_word
    and       $t4,$t0,$t7
    srl       $t5,$t1,16
    or        $t4,$t4,$t5
    .endm

    .macro pack_fixed_words first
    /* Two words of high halfwords, then two words of low halfwords. */
    pack_first_word
    .ifnb \first
    .globl \first
\first:
    .endif
    sw        $t4,0($a3)
    and       $t4,$t2,$t7
    srl       $t5,$t3,16
    or        $t4,$t4,$t5
    sw        $t4,4($a3)
    sll       $t4,$t0,16
    andi      $t5,$t1,0xffff
    or        $t4,$t4,$t5
    sw        $t4,8($a3)
    sll       $t4,$t2,16
    andi      $t5,$t3,0xffff
    or        $t4,$t4,$t5
    sw        $t4,12($a3)
    .endm

    .macro pack_convert offset, input, scaled, word
    lwc1      \input,\offset($a0)
    mul.s     \scaled,\input,$f16
    trunc.w.s \input,\scaled
    mfc1      \word,\input
    .endm

    .macro pack_inputs spaced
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
    pack_convert 0,$f0,$f8,$t0
    pack_convert 4,$f1,$f9,$t1
    pack_convert 8,$f2,$f10,$t2
    pack_convert 12,$f3,$f11,$t3
    .endif
    .endm

    /* Shared by CPK1 and the refresh-gated prefixes. The loop counter,
       operands, integer stores and final iteration branch use the same
       registers in both workers. */
    .macro pack_rows spaced,prestore=0
.Lpack_row\@:
    pack_inputs \spaced
    .if \prestore
    pack_first_word
    .else
    pack_fixed_words
    addiu     $a0,$a0,16
    addiu     $t6,$t6,-1
    bnez      $t6,.Lpack_row\@
     addiu    $a3,$a3,16
    .endif
    .endm
