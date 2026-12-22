    /* All gates use the store completion stamp from their own visit.
       The loop returns its last negative and first changed read in registers. */
    .macro nzf_wait
1:  mfc0    $t1,$9
    subu    $t9,$t1,$t0
    bltz    $t9,1b
     nop
    .endm

    .macro nzf_hold start, where
    addiu   $t0,$a2,\start
    nzf_wait
    mfc0    $t1,$9
    beqz    $t5,2f
     nop
    /* Offsets increase by one RGBA16 word. The extra two pixels are
       from the same image's early and late rows. Save only after close. */
    lw      $t2,0($v1)
    lw      $t3,4($v1)
    lw      $t4,8($v1)
    lw      $t6,12($v1)
    lw      $t7,16($v1)
    lw      $t8,20($v1)
    lw      $s2,0($s0)
    lw      $s4,0($s1)
    mfc0    $t9,$9
    sw      $t4,\where+16($a0)
    sw      $t6,\where+20($a0)
    sw      $t7,\where+24($a0)
    sw      $t8,\where+28($a0)
    sw      $s2,\where+32($a0)
    b       3f
     sw     $s4,\where+36($a0)
2:  lw      $t2,8($s3)
    lw      $t3,12($s3)
    mfc0    $t9,$9
3:  sw      $t1,\where+0($a0)
    sw      $t9,\where+4($a0)
    sw      $t2,\where+8($a0)
    sw      $t3,\where+12($a0)
    .endm

    sw      $a1,RASTER_OFFER_LO($a0)
    sw      $a2,RASTER_OFFER_HI($a0)
    sw      $a3,RASTER_BEAM($a0)
    addu    $t0,$a2,$v0
    nzf_wait
    mfc0    $t1,$9
    sw      $t6,12($s3)
    sync
    mfc0    $a2,$9
    sw      $t1,NZF_SET+0($a0)
    sw      $a2,NZF_SET+4($a0)
    sltiu   $t0,$t5,2
    beqz    $t0,.Lnzf_pre
     nop
    lw      $s0,NZF_EARLY_ADDRESS($a0)
    lw      $s1,NZF_LATE_ADDRESS($a0)
    nzf_hold NZF_FIRST_AGE,NZF_FIRST
    nzf_hold NZF_SECOND_AGE,NZF_SECOND
    addiu   $v1,$s3,8
.Lnzf_pre:
    addiu   $t0,$a2,NZF_PRE_AGE
    nzf_wait
    mfc0    $s0,$9
    lw      $s1,0($v1)
    mfc0    $s2,$9
    addiu   $t0,$a2,NZF_THAW_AGE
    lw      $t6,NZF_CLEAR_WORD($a0)
    nzf_wait
    mfc0    $t1,$9
    sw      $t6,12($s3)
    sync
    mfc0    $a3,$9
    sw      $s0,NZF_BEFORE+0($a0)
    sw      $s2,NZF_BEFORE+4($a0)
    sw      $s1,NZF_BEFORE+8($a0)
    sw      $t1,NZF_CLEAR+0($a0)
    sw      $a3,NZF_CLEAR+4($a0)
    addiu   $t0,$t5,-NZF_STRIP
    beqz    $t0,.Lreturn
     nop

    /* A color already painted at the last held sample is left censored. */
    sltiu   $t0,$t5,NZF_COLOR
    bnez    $t0,.Lnzf_init
     nop
    li      $t0,NZF_BACKGROUND
    bne     $s1,$t0,.Lreturn
     nop
.Lnzf_init:
    addiu   $t0,$a3,24
    addiu   $s5,$a3,NZF_POLL_LIMIT
    move    $v0,$zero
.Lnzf_poll:
    nzf_wait
    mfc0    $t1,$9
    lw      $t2,0($v1)
    mfc0    $t3,$9
    addiu   $v0,$v0,1
    bne     $t2,$s1,.Lnzf_changed
     nop
    move    $s0,$t1
    move    $s2,$t3
    addiu   $t0,$t0,NZF_POLL_STEP
    subu    $t9,$t0,$s5
    bltz    $t9,.Lnzf_poll
     nop
    b       .Lnzf_log
     nop
.Lnzf_changed:
    sw      $t1,NZF_NEXT+0($a0)
    sw      $t3,NZF_NEXT+4($a0)
    sw      $t2,NZF_NEXT+8($a0)
.Lnzf_log:
    sw      $s0,NZF_LAST+0($a0)
    sw      $s2,NZF_LAST+4($a0)
    sw      $s1,NZF_LAST+8($a0)
    sw      $v0,NZF_POLLS($a0)
