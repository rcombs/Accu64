/* The #960 ring adapted by #1473. Keep the first and eighth load
   timestamps and dependent pointer uses together across observers. */
    .macro ring_step sham, increment=LINE_BYTES
    .if \sham
    addiu   $a0,$a0,\increment
    .else
    lw      $a0,0($a0)
    .endif
    .endm

    .macro ring_prefix sham
    mfc0    $t0,$9
    ring_step \sham
    move    $t6,$a0
    mfc0    $v1,$9
    .rept PREFIX_LINES-1
    ring_step \sham
    .endr
    move    $t7,$a0
    mfc0    $t1,$9
    .endm
