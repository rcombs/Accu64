/* The short SPA1 CPU image. Define the slot and tag constants in the
   including assembler. This image makes no data or register-bus access. */
    .macro spa_register_body name
    .balign 32
\name:
    mfc0    $v1,$9
    move    $t2,$s3
    ori     $a1,$zero,SCR_TAG
    .rept SPA_TAP_FIRST - 3
    or      $t8,$s6,$t2
    .endr
    mfc0    $t9,$9
    .rept SPA_TAP_SECOND - SPA_TAP_FIRST - 1
    or      $t8,$s6,$t2
    .endr
    mfc0    $a2,$9
    .rept SPA_TERMINAL_SLOT - SPA_TAP_SECOND - 1
    or      $t8,$s6,$t2
    .endr
    mfc0    $a3,$9
    sync
    .rept 8
    nop
    .endr
    mfc0    $v0,$9
    jr      $ra
     nop
    .org \name+4*SPA_WORDS
    .endm
