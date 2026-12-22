    .macro kseg1_dependent_load
    mfc0    $t0,$9
    lw      $t1,0($a0)
    xori    $t2,$t1,0x5e37
    mfc0    $v1,$9
    .endm
