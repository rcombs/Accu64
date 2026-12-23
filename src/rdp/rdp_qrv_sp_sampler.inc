    /* END has already been offered at the common QRV gate. A parked
       visit traverses the same Count gate with the release store annulled. */
    addiu   $t1,$s5,QSV_RELEASE_AGE
1:  mfc0    $t0,$9
    subu    $t2,$t0,$t1
    bltz    $t2,1b
     nop
    lui     $t7,0xa404
    ori     $t1,$zero,1
    mfc0    $t0,$9
    bnezl   $s7,2f
     sw     $t1,16($t7)
2:  sync
    mfc0    $t2,$9
    sw      $t0,QSV_RELEASE($s0)
    sw      $s7,QSV_RELEASE+4($s0)
    sw      $t2,QSV_RELEASE+8($s0)
    beqz    $s6,.Lqsv_cause
     nop

    /* One uncached LHU at the shared CPU observation PC. */
3:  mfc0    $t0,$9
    subu    $t1,$t0,$s1
    bltz    $t1,3b
     nop
    mfc0    $t0,$9
accu_qdr_marker:
    lhu     $t1,0($s6)
    mfc0    $t2,$9
    sw      $t0,QSV_CPU($s0)
    sw      $t1,QSV_CPU+4($s0)
    b       .Lqsv_dp
     sw     $t2,QSV_CPU+8($s0)

.Lqsv_cause:
    /* Only MI.SP is unmasked at MI. CPU exception delivery is disabled.
       Keep both Cause observations in registers until the marker. */
    addiu   $s1,$s1,8192
    move    $t3,$t0
    mfc0    $t4,$13
    move    $t5,$t2
4:  mfc0    $t0,$9
    mfc0    $t1,$13
    mfc0    $t2,$9
    andi    $t6,$t1,0x400
    bnez    $t6,5f
     subu   $t6,$t2,$s1
    move    $t3,$t0
    move    $t4,$t1
    bltz    $t6,4b
     move   $t5,$t2
    b       .Lqsv_dp
     nop
5:  sw      $t3,QSV_SP_OLD($s0)
    sw      $t4,QSV_SP_OLD+4($s0)
    sw      $t5,QSV_SP_OLD+8($s0)
    sw      $t0,QSV_SP_NEW($s0)
    sw      $t1,QSV_SP_NEW+4($s0)
    sw      $t2,QSV_SP_NEW+8($s0)

.Lqsv_dp:
    addiu   $s1,$s5,QSV_DP_AGE
    li      $s7,QDR_STOP_AGE
    addu    $s7,$s7,$s5
    lui     $s6,0xa430
    move    $t3,$zero
    move    $t4,$zero
    move    $t5,$zero
6:  mfc0    $t0,$9
    subu    $t1,$t0,$s1
    bltz    $t1,6b
     nop
    subu    $t1,$t0,$s7
    bgez    $t1,.Lqsv_done
     nop
    mfc0    $t0,$9
    lw      $t1,8($s6)
    mfc0    $t2,$9
    andi    $t6,$t1,0x20
    bnez    $t6,7f
     addiu  $s1,$t0,QDR_POLL_STEP
    move    $t3,$t0
    move    $t4,$t1
    b       6b
     move   $t5,$t2
7:  sw      $t3,QSV_DP_OLD($s0)
    sw      $t4,QSV_DP_OLD+4($s0)
    sw      $t5,QSV_DP_OLD+8($s0)
    sw      $t0,QSV_DP_NEW($s0)
    sw      $t1,QSV_DP_NEW+4($s0)
    sw      $t2,QSV_DP_NEW+8($s0)
.Lqsv_done:
    sw      $t0,QDR_DONE($s0)
