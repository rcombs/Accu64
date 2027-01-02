    .macro si_completion_sample
    mfc0    $t0,$9
    lw      $t7,24($s0)
    mfc0    $t1,$9
    lw      $t8,8($s1)
    mfc0    $t2,$9
    .endm

    /* s0/s1 hold the SI and MI bases, a1 the offer Count and a2
       the report address. Both completion brackets stay in registers
       through the last observation. Return idle/IRQ upper taps in t5/t6. */
    .macro si_completion_edges bad,limit=8192,first,limit_reg
    move    $t3,$a1
    move    $t4,$a1
    move    $t5,$zero
    move    $t6,$zero
    .ifnb \first
\first:
    .endif
    si_completion_sample
    .ifnb \first
    move    $v1,$t0
    .endif
    move    $k0,$t7
    b       11f
     move   $k1,$t8
10:
    si_completion_sample
11:
    bnez    $t5,2f
     andi   $t9,$t7,3
    beqz    $t9,1f
     nop
    b       2f
     move   $t3,$t0
1:  move    $t5,$t1
2:  bnez    $t6,4f
     andi   $t9,$t8,2
    bnez    $t9,3f
     nop
    b       4f
     move   $t4,$t1
3:  move    $t6,$t2
4:  beqz    $t5,5f
     nop
    bnez    $t6,6f
     nop
5:  subu    $t9,$t2,$a1
    .ifnb \limit_reg
    sltu    $t9,$t9,\limit_reg
    .else
    sltiu   $t9,$t9,\limit
    .endif
    bnez    $t9,10b
     nop
    b       \bad
     nop
6:  sw      $t3,0($a2)
    sw      $t5,4($a2)
    sw      $t4,8($a2)
    sw      $t6,12($a2)
    sw      $k0,16($a2)
    sw      $k1,20($a2)
    sw      $t7,24($a2)
    jr      $ra
     sw     $t8,28($a2)
    .endm
