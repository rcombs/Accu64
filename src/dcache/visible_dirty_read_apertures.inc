/* Shared fixed issue path, including the branch delay and every Count tap. */
    .macro vdr_apertures runway,opening,demand,pad,peer,close
    .balign 32
\runway:
    .rept 5
    nop
    .endr
    b       \opening
     nop

\opening:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
\demand:
    lw      $a2,0($s1)
    or      $a2,$a2,$zero
    jr      $s3
     nop

\pad:
    .rept VDR_PAD_CLOCKS
    nop
    .endr
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
\peer:
    lw      $v0,0($s2)
    or      $v0,$v0,$zero
\close:
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9

    .endm
