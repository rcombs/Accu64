    /* The terminal CURRENT and raw MI visits use the LBL1 observer.
       Other visits either read one register or track the intake cursor. */
    lw      $s2,RIGHT_EDGE_OBSERVER($a0)
    sltiu   $t9,$s2,LOAD_INTAKE_REG_BASE
    bnez    $t9,.Lintake_low_mode
     nop

    addiu   $t9,$s2,-LOAD_INTAKE_REG_BASE
    sll     $t9,$t9,2
    addu    $t9,$s3,$t9
    lw      $t0,LOAD_INTAKE_AGE_OFFSET($a0)
    addu    $t0,$a2,$t0
1:  mfc0    $t1,$9
    subu    $t2,$t1,$t0
    bltz    $t2,1b
     nop
    mfc0    $t1,$9
    .globl accu_loadblock_intake_read
accu_loadblock_intake_read:
    lw      $t2,0($t9)
    mfc0    $t3,$9
    sw      $t1,FOOTPRINT_CUT1+0($a0)
    sw      $t3,FOOTPRINT_CUT1+4($a0)
    sw      $t2,FOOTPRINT_CUT1+8($a0)
    b       .Lright_done
     addiu  $v0,$zero,1

.Lintake_low_mode:
    bnez    $s2,.Lintake_endpoint
     nop

    /* Track last unchanged and last at/below the initial prefix.
       Keep all observations in registers until the second edge. */
    addiu   $t0,$a2,8
    addiu   $v1,$s0,LOAD_INTAKE_PREFIX_BYTES
    move    $t4,$zero
    move    $t7,$a1
    move    $t8,$a1
    lw      $s1,RASTER_PREVIOUS($a0)
    move    $s4,$s1
    move    $v0,$zero
    li      $s5,LOAD_INTAKE_PROGRESS_LIMIT
.Lintake_poll:
    mfc0    $t1,$9
    subu    $t9,$t1,$t0
    bltz    $t9,.Lintake_poll
     nop
    mfc0    $t1,$9
    lw      $t2,8($s3)
    mfc0    $t3,$9
    bnez    $t4,.Lintake_refill
     addiu  $v0,$v0,1
    sltu    $t9,$s0,$t2
    beqz    $t9,.Lintake_unchanged
     nop
    move    $t4,$t1
    move    $t5,$t3
    b       .Lintake_refill
     move   $t6,$t2
.Lintake_unchanged:
    move    $t7,$t1
    move    $s1,$t2
.Lintake_refill:
    sltu    $t9,$v1,$t2
    bnez    $t9,.Lintake_found
     nop
    move    $t8,$t1
    move    $s4,$t2
    addiu   $t0,$t0,LOAD_INTAKE_PROGRESS_STEP
    subu    $t9,$t3,$a2
    sltu    $t9,$t9,$s5
    bnez    $t9,.Lintake_poll
     nop
    b       .Lright_done
     nop
.Lintake_found:
    sw      $t7,FOOTPRINT_CUT1+0($a0)
    sw      $t5,FOOTPRINT_CUT1+4($a0)
    sw      $t6,FOOTPRINT_CUT1+8($a0)
    sw      $t4,FOOTPRINT_CUT1+12($a0)
    sw      $s1,FOOTPRINT_CUT1+16($a0)
    sw      $t8,FOOTPRINT_CUT2+0($a0)
    sw      $t3,FOOTPRINT_CUT2+4($a0)
    sw      $t2,FOOTPRINT_CUT2+8($a0)
    sw      $t1,FOOTPRINT_CUT2+12($a0)
    b       .Lright_done
     sw     $s4,FOOTPRINT_CUT2+16($a0)
.Lintake_endpoint:
