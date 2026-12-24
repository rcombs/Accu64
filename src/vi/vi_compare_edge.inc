/* Bracket consecutive CURRENT values with Count. The last read of the
   old line and the first read of the new line delimit the event. */
    .macro accu_vi_compare_edge line
    lui     $t1,0x18
    mfc0    $t4,$9
    lw      $t2,16($s4)
    mfc0    $t5,$9
    addu    $t1,$t1,$t5
    addiu   $a3,\line,-2
.Ledge_loop\@:
    mfc0    $t6,$9
    lw      $t3,16($s4)
    mfc0    $t7,$9
    xor     $t8,$t2,$a3
    xor     $t9,$t3,\line
    or      $t8,$t8,$t9
    andi    $t8,$t8,0x3fe
    beqz    $t8,.Ledge_hit\@
     subu   $t9,$t7,$t1
    move    $t2,$t3
    move    $t4,$t6
    bltz    $t9,.Ledge_loop\@
     move   $t5,$t7
    jr      $ra
     move   $v0,$zero
.Ledge_hit\@:
    jr      $ra
     ori    $v0,$zero,1
    .endm
