    .set noreorder
    .text

    .macro pair spaced, first, second
    \first
    .if \spaced
    nop
    \second
    .else
    \second
    nop
    .endif
    nop
    .endm

    /* a0: cached arena, a1/a3: store tags, a2: uncached result. */
    .macro body name, spaced, first, second, next_first, next_second, mirror_base=0
    .balign 32
    .globl \name
    .ent \name
\name:
    la      $t3,.Lwarm\@
    la      $t4,.Lend\@
1:
    cache   0x14,0($t3)
    addiu   $t3,$t3,32
    bne     $t3,$t4,1b
    .if \mirror_base
     move   $t9,$a0
    .else
     nop
    .endif
    .balign 32
.Lwarm\@:
    lw      $t2,0($a0)
    lw      $v1,32($a0)
    move    $t2,$a1
    move    $v1,$a1
    mfc0    $t0,$9
    .rept 32
    pair    \spaced,"\first","\second"
    pair    \spaced,"\next_first","\next_second"
    .endr
    mfc0    $t1,$9
    sw      $t0,0($a2)
    sw      $t1,4($a2)
    sw      $t2,8($a2)
    jr      $ra
     sw     $v1,12($a2)
    .balign 32
.Lend\@:
    .end \name
    .endm

    .macro matrix name, first, second, next_first, next_second
    body    \name\()_adjacent,0,"\first","\second","\next_first","\next_second"
    body    \name\()_spaced,1,"\first","\second","\next_first","\next_second"
    .endm

    .macro constant name, first, second
    matrix  \name,"\first","\second","\first","\second"
    .endm

    constant integer,           "or $t2,$a1,$zero", "or $v1,$a1,$zero"
    constant lw_lw_split,       "lw $t2,0($a0)",    "lw $v1,32($a0)"
    constant lw_lw_line,        "lw $t2,0($a0)",    "lw $v1,4($a0)"
    constant lw_lw_address,     "lw $t2,0($a0)",    "lw $v1,0($t2)"
    constant lw_sw_split,       "lw $v1,32($a0)",   "sw $a1,0($a0)"
    constant lw_sw_line,        "lw $v1,4($a0)",    "sw $a1,0($a0)"
    matrix   lw_sw_word,        "lw $v1,0($a0)",    "sw $a1,0($a0)", "lw $v1,0($a0)", "sw $a3,0($a0)"
    constant lw_sw_data,        "lw $v1,32($a0)",   "sw $v1,0($a0)"
    constant sw_lw_split,       "sw $a1,0($a0)",    "lw $v1,32($a0)"
    constant sw_lw_line,        "sw $a1,0($a0)",    "lw $v1,4($a0)"
    matrix   sw_lw_word,        "sw $a1,0($a0)",    "lw $v1,0($a0)", "sw $a3,0($a0)", "lw $v1,0($a0)"
    constant sw_sw_split,       "sw $a1,0($a0)",    "sw $a1,32($a0)"

    /* Both loads have independent destinations and equal effective addresses. */
    constant nop_lw_word, "nop",           "lw $v1,0($a0)"
    constant lw_lw_word,  "lw $t2,0($a0)", "lw $v1,0($a0)"
    body lw_lw_word_bases_adjacent,0,"lw $t2,0($a0)","lw $v1,0($t9)","lw $t2,0($a0)","lw $v1,0($t9)",1
    body lw_lw_word_bases_spaced,1,"lw $t2,0($a0)","lw $v1,0($t9)","lw $t2,0($a0)","lw $v1,0($t9)",1
