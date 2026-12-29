/* Read-only BANK aperture sampler shared by the boot and mapped scopes. */
    .macro ri_marker_gate deadline, temp
1:  mfc0    \temp,$9
    subu    \temp,\temp,\deadline
    bltz    \temp,1b
     nop
    .endm

    .macro ri_horizontal_marker image, end, groups, period, markers, stride, span, step=4, center=44, short_span=0
    .balign 32
    .globl \image, \end
\image:
    addiu   $sp,$sp,-48
    sw      $ra,0($sp)
    sw      $s0,4($sp)
    sw      $s1,8($sp)
    sw      $s2,12($sp)
    sw      $s3,16($sp)
    sw      $s4,20($sp)
    sw      $s5,24($sp)
    sw      $s7,28($sp)
    sw      $k0,32($sp)
    sw      $k1,36($sp)
    move    $s0,$a0                    /* Record destination. */
    move    $s1,$a1                    /* Anchor and terminal stamp. */
    move    $s2,$zero                  /* Completed marker count. */
    sru_refresh_poll 2048,0
    beqz    $v1,.Lbdl_return\@
     move   $s7,$t9
    sw      $v0,0($s1)
    sw      $t7,4($s1)
    sw      $t4,8($s1)
    subu    $s3,$t7,$v0
    srl     $s3,$s3,1
    addu    $s3,$s3,$v0
    addiu   $s3,$s3,\period
    move    $s4,$zero

.Lbdl_marker\@:
    /* Three far quiet shots identify all raw Count residues. The dense
       shots advance through the RI aperture at the selected spacing. */
    sltiu   $t0,$s4,3
    bnez    $t0,1f
     addiu  $s5,$s4,-98
    .if \step == 1
    addiu   $s5,$s4,-\center
    .else
    sll     $s5,$s4,2
    addiu   $s5,$s5,-\center
    .endif
    /* Leave more clearance at the outside shots across the sparse
       spans. Interior shots use consecutive steps. */
    ori     $t0,$zero,3
    bne     $s4,$t0,2f
     ori    $t0,$zero,\markers-1
    addiu   $s5,$s5,-8
2:  bne     $s4,$t0,1f
     nop
    addiu   $s5,$s5,8
1:  addu    $v0,$s3,$s5
    .if \short_span
    /* Offset the second train by two Count and sample the other half.
       The caller selects two trains before launch or three after it. */
    sltiu   $a3,$s2,\markers
    xori    $a3,$a3,1
    sltiu   $t0,$s2,2*\markers
    and     $a3,$a3,$t0
    sll     $t0,$a3,1
    addu    $v0,$v0,$t0
    .endif
    addiu   $t8,$s3,-220
    ri_marker_gate $t8,$t0
    mfc0    $k0,$9
    lw      $k1,16($s7)
    or      $k1,$k1,$zero
    addiu   $t8,$v0,-56
    ri_marker_gate $t8,$t0
    /* Use the same one-clock delay calculation as the ROS1 sampler.
       Count half zero names the first opening stamp. */
    bal     .Lbdl_exact\@
     nop

    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    nop
    lw      $t2,16($s7)
    or      $t2,$t2,$zero
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9

    addiu   $t8,$s3,220
    ri_marker_gate $t8,$t5
    mfc0    $t5,$9
    lw      $t6,16($s7)
    or      $t6,$t6,$zero
    sw      $k0,0($s0)
    sw      $k1,4($s0)
    sw      $t0,8($s0)
    sw      $t1,12($s0)
    sw      $t2,16($s0)
    sw      $t3,20($s0)
    sw      $t4,24($s0)
    sw      $t5,28($s0)
    sw      $t6,32($s0)
    sync

    addiu   $s2,$s2,1
    addiu   $s0,$s0,\stride
    addiu   $s4,$s4,1
    .if \short_span
    move    $t0,$a2
    .else
    ori     $t0,$zero,\groups*\markers
    .endif
    beq     $s2,$t0,.Lbdl_finish\@
     addiu  $s3,$s3,\period
    ori     $t0,$zero,\markers
    bne     $s4,$t0,.Lbdl_marker\@
     nop
    .if \short_span
    ori     $t0,$zero,\markers
    beq     $s2,$t0,1f
     li     $t0,(\short_span-\markers)*\period
    li      $t0,(\span-\short_span-\markers)*\period
1:
    .else
    li      $t0,(\span-\markers)*\period
    .endif
    addu    $s3,$s3,$t0
    b       .Lbdl_marker\@
     move   $s4,$zero

.Lbdl_finish\@:
    mfc0    $t0,$9
    sw      $t0,12($s1)
.Lbdl_return\@:
    move    $v0,$s2
    lw      $ra,0($sp)
    lw      $s0,4($sp)
    lw      $s1,8($sp)
    lw      $s2,12($sp)
    lw      $s3,16($sp)
    lw      $s4,20($sp)
    lw      $s5,24($sp)
    lw      $s7,28($sp)
    lw      $k0,32($sp)
    lw      $k1,36($sp)
    jr      $ra
     addiu  $sp,$sp,48

    /* The first tap to the instruction after return takes 21 clocks
       plus the selected delay. The caller enters at least 50 Count early. */
.Lbdl_exact\@:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    subu    $t1,$t1,$t0
    addiu   $t1,$t1,-1
    subu    $t0,$v0,$t0
    sll     $t0,$t0,1
    .if \short_span
    addu    $t0,$t0,$a3
    .else
    nop                                /* The desired opening half is zero. */
    .endif
    subu    $t0,$t0,$t1
    addiu   $t0,$t0,-21
    bltz    $t0,.Lbdl_finish\@
     andi   $t1,$t0,1
    srl     $t0,$t0,1
    beqz    $t1,1f
     nop
    nop
1:  bnez    $t0,1b
     addiu  $t0,$t0,-1
    jr      $ra
     nop
    .balign 32
\end:
    .endm

