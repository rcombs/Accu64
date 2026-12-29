/* SRU1 read-only BANK transition poll. v0 and t7 bracket the edge. */
    .macro sru_refresh_poll limit=2048,falling=0,count_limit=0
    lui     $t9,0xa470
    lui     $t3,1
    ori     $t2,$zero,\limit
    move    $v0,$zero
    move    $v1,$zero
    .if \count_limit
    mfc0    $t5,$9
    .endif
3:  mfc0    $t6,$9
    lw      $t4,16($t9)
    and     $t4,$t4,$t3
    mfc0    $t7,$9
    .if \count_limit
    subu    $t8,$t7,$t5
    sltiu   $t8,$t8,\count_limit
    beqz    $t8,7f
     nop
    .endif
    .if \falling
    beqz    $t4,4f
    .else
    bnez    $t4,4f
    .endif
     addiu  $t2,$t2,-1
    move    $v0,$t6
    ori     $v1,$zero,1
    b       5f
     nop
4:  bnez    $v1,6f
     nop
5:  bnez    $t2,3b
     nop
    .if \count_limit
7:
    .endif
    move    $v0,$t7
    move    $v1,$zero
6:
    .endm
