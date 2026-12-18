    .balign 32
.Llaunch:
    mfc0    $t0,$9
    move    $s4,$t0
    lw      $s5,16($s2)
    li      $t9,2000000
.Lpoll:
    mfc0    $t4,$9
    lw      $v1,16($s2)
    andi    $t1,$v1,0x3fe
#ifdef ZERO_FIRST_STORE
    xor     $t1,$t1,$a2
#else
    xori    $t1,$t1,HALF_LINE
#endif
    bnez    $t1,.Lnext
     andi   $t1,$s5,0x3fe
#ifdef ZERO_FIRST_STORE
    xor     $t1,$t1,$a3
#else
    xori    $t1,$t1,HALF_LINE-2
#endif
    beqz    $t1,.Ledge
     nop
.Lnext:
    move    $s5,$v1
    subu    $t1,$t4,$t0
    sltu    $t1,$t1,$t9
    bnez    $t1,.Lpoll
     move   $s4,$t4
    b       .Lreturn
     li     $v0,1
.Ledge:
    mfc0    $t5,$9
    sw      $s4,EDGE_LO($s1)
    sw      $t5,EDGE_HI($s1)
    sw      $s5,PREVIOUS($s1)
    sw      $v1,CURRENT($s1)
    addu    $t5,$t5,$s3
