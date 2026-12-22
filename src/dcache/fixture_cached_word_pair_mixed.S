    .set noreorder
    .text

    /* a0: data arena, a1: deadline, a2: uncached result, a3: copied entry.
       All four bodies execute from the same warmed I-cache lines. */
    .macro body name, spaced, base, offset
    .balign 32
    .globl \name, \name\()_end
    .ent \name
\name:
    cache   0x14,32($a3)
    cache   0x14,64($a3)
1:
    mfc0    $t3,$9
    subu    $t4,$t3,$a1
    bltz    $t4,1b
     nop
    .balign 32
    mfc0    $t0,$9
    lw      $t2,0($a0)
    .if \spaced
    nop
    lw      $v1,\offset(\base)
    .else
    lw      $v1,\offset(\base)
    nop
    .endif
    nop
    mfc0    $t1,$9
    xor     $t5,$t2,$v1
    mfc0    $t6,$9
    sw      $t0,0($a2)
    sw      $t1,4($a2)
    sw      $t6,8($a2)
    sw      $t2,12($a2)
    sw      $v1,16($a2)
    jr      $ra
     sw     $t5,20($a2)
\name\()_end:
    .end \name
    .endm

    body mixed_independent_adjacent, 0, $a0, 32
    body mixed_independent_spaced,   1, $a0, 32
    body mixed_dependent_adjacent,   0, $t2, 0
    body mixed_dependent_spaced,     1, $t2, 0
