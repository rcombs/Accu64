/* Copied I-cache fixture, shared by the IVP, DSC, IBW and ISW images. */
    .macro ivp_runner image,offer,close,crossing=0,extra=0,guarded=0,base=IVP_CODE,witness=0,signal=0,tail=0
\image:
    /* a0 = target PC, a1 = line to make resident (zero for invalid),
       a2 = fixed live work area, a3 = requested prime issue phase. */
    sd      $s0,IVP_SAVED_REGS($a2)
    sd      $s1,IVP_SAVED_REGS+8($a2)
    sd      $s2,IVP_SAVED_REGS+16($a2)
    sd      $s3,IVP_SAVED_REGS+24($a2)
    sd      $s4,IVP_SAVED_REGS+32($a2)
    sd      $s5,IVP_SAVED_REGS+40($a2)
    sd      $s6,IVP_SAVED_REGS+48($a2)
    sd      $s7,IVP_SAVED_REGS+56($a2)
    move    $s7,$ra
    mfc0    $t3,$28
    mfc0    $t4,$29
    sw      $t3,IVP_SAVED_TAG($a2)
    sw      $t4,IVP_SAVED_TAG+4($a2)
    lw      $s0,IVP_PRIME_ADDR($a2)
    .if \guarded
    .if \crossing
    lw      $at,DSC_ORIGIN($a2)
    lui     $t8,(\base >> 16)
    ori     $t8,$t8,%lo(\base+(.Lopen\@-\image))
    li      $t3,DSC_GATE_CODE
    addiu   $t4,$t3,DSC_GATE_BYTES
8:  cache   0x14,0($t3)
    addiu   $t3,$t3,32
    bne     $t3,$t4,8b
     nop
    .else
    lw      $v1,IVG_RUNWAY_PC($a2)
    .endif
    .endif
    li      $t3,\base
    addiu   $t4,$t3,IVP_CODE_BYTES+\extra+\tail
1:  cache   0x14,0($t3)
    addiu   $t3,$t3,32
    bne     $t3,$t4,1b
     nop

    cache   0x00,0($a0)
    beqz    $a1,2f
     nop
    cache   0x14,0($a1)
2:  sync
    .if \crossing
    /* The follower uses the next index, irrespective of the entry's
       offset. Prepare it before the final uncached RDRAM prime. */
    lw      $t4,DSC_PREP_FOLLOWER($a2)
    cache   0x14,0($t4)
    cache   0x04,32($a0)
    nop
    nop
    mfc0    $t3,$28
    nop
    sw      $t3,DSC_FOLLOWER_TAGS($a2)
    sync
    .endif
    /* Figure 5-18 of the VR4300 User's Manual defines the I-cache
       tag valid bit. Tag observation has no external data read. */
    cache   0x04,0($a0)
    nop
    nop
    mfc0    $t3,$28
    lui     $t4,0xa470
    lw      $s1,16($t4)
    sw      $t3,IVP_TAGS($a2)
    sync
    .if \witness || \signal
    /* Warm the only cached data line used by the target image after
       the last setup store and before acquiring the beam edge. */
    lw      $t3,IBW_WARM_WORD($a2)
    .endif

    .if \signal
    /* VI is stopped. Acquire a rising RI bank edge before either
       launch, then stop reading devices until the fixed observer wait. */
    lui     $s5,0xa440
    lw      $s4,16($s5)
    lui     $t9,0xa470
    mfc0    $t5,$9
    lui     $t0,0x0001
    addu    $t5,$t5,$t0
    mfc0    $t4,$9
    lw      $t1,16($t9)
7:  mfc0    $s2,$9
    lw      $s1,16($t9)
    mfc0    $s3,$9
    nor     $t2,$t1,$zero
    and     $t2,$t2,$s1
    and     $t2,$t2,$t0
    bnez    $t2,9f
     subu   $t2,$s3,$t5
    move    $t4,$s2
    bltz    $t2,7b
     move   $t1,$s1
    b       .Labort\@
     nop
9:  move    $s2,$t4
    .else
    /* The counter stays enabled with H_START zero, as in ICL1.
       Use a fresh ordinary line inside the passing V window. */
    lui     $s5,0xa440
    mfc0    $s2,$9
    lw      $s4,16($s5)
    lui     $t5,0x0010
    addu    $t5,$t5,$s2
3:  mfc0    $t6,$9
    lw      $t4,16($s5)
    mfc0    $s3,$9
    addiu   $t0,$s4,2
    xor     $t0,$t0,$t4
    sltiu   $t1,$t4,IVP_FIRST_LINE
    or      $t0,$t0,$t1
    sltiu   $t1,$t4,IVP_LAST_LINE+1
    xori    $t1,$t1,1
    or      $t0,$t0,$t1
    beqz    $t0,4f
     subu   $t2,$s3,$t5
    bgez    $t2,.Labort\@
     move   $s4,$t4
    b       3b
     move   $s2,$t6
4:  move    $s4,$t4
    .endif
    li      $t9,\base+IVP_PAD+\extra+20
    mfc0    $t6,$9
5:  subu    $t6,$t6,$s3
    sltiu   $t6,$t6,IVP_AGE
    bnez    $t6,5b
     mfc0   $t6,$9
    .if \guarded && \crossing
    accu_count_phase_jump $at
    .else
    accu_count_phase_jump
    .endif

.Lreport\@:
    .if \signal
    sw      $t3,ISW_RELEASE($a2)
    sw      $t4,ISW_RELEASE+4($a2)
    .endif
    .if \witness
    sw      $a3,IBW_COUNT_SAMPLE($a2)
    .endif
    .if \guarded && \crossing
    move    $t3,$s0
    move    $t4,$v1
    .endif
    sw      $t3,IVP_PRIME_STAMPS($a2)
    sw      $t4,IVP_PRIME_STAMPS+4($a2)
    sw      $t5,IVP_PRIME_STAMPS+8($a2)
    sw      $a1,IVP_PRIME_RETURN($a2)
    sw      $s6,IVP_PRIME_DATA($a2)
    sw      $t6,IVP_STAMPS($a2)
    sw      $t7,IVP_STAMPS+4($a2)
    sw      $t8,IVP_STAMPS+8($a2)
    sw      $t0,IVP_STAMPS+12($a2)
    sw      $t1,IVP_STAMPS+16($a2)
    sw      $t2,IVP_STAMPS+20($a2)
    sw      $v0,IVP_MARKER($a2)
    lw      $t4,16($s5)
    lui     $t3,0xa470
    lw      $t3,16($t3)
    sw      $s4,IVP_BEAM($a2)
    sw      $t4,IVP_BEAM+4($a2)
    sw      $s2,IVP_EDGE($a2)
    sw      $s3,IVP_EDGE+4($a2)
    sw      $s1,IVP_RI($a2)
    sw      $t3,IVP_RI+4($a2)
    cache   0x04,0($a0)
    nop
    nop
    mfc0    $t4,$28
    nop
    sw      $t4,IVP_TAGS+4($a2)
    .if \crossing
    cache   0x04,32($a0)
    nop
    nop
    mfc0    $t4,$28
    nop
    sw      $t4,DSC_FOLLOWER_TAGS+4($a2)
    .endif
    b       .Ldone\@
     move   $v0,$zero
.Labort\@:
    .if \signal
    sw      $s1,IVP_RI($a2)
    sw      $s2,IVP_EDGE($a2)
    sw      $s3,IVP_EDGE+4($a2)
    .endif
    ori     $v0,$zero,1
.Ldone\@:
    lw      $t3,IVP_SAVED_TAG($a2)
    lw      $t4,IVP_SAVED_TAG+4($a2)
    mtc0    $t3,$28
    mtc0    $t4,$29
    move    $ra,$s7
    ld      $s0,IVP_SAVED_REGS($a2)
    ld      $s1,IVP_SAVED_REGS+8($a2)
    ld      $s2,IVP_SAVED_REGS+16($a2)
    ld      $s3,IVP_SAVED_REGS+24($a2)
    ld      $s4,IVP_SAVED_REGS+32($a2)
    ld      $s5,IVP_SAVED_REGS+40($a2)
    ld      $s6,IVP_SAVED_REGS+48($a2)
    ld      $s7,IVP_SAVED_REGS+56($a2)
    jr      $ra
     nop

    .org \image+IVP_PAD+\extra
    .rept 5
    nop
    .endr
    b       .Lprime\@
     nop
    .org \image+IVP_PRIME+\extra-16*\guarded
.Lprime\@:
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
    lw      $s6,0($s0)
    or      $s6,$s6,$zero
    mfc0    $a1,$9
    .if \guarded
    .if \crossing
    /* Preserve the prime brackets across a second, register-only gate. */
    move    $s0,$t3
    move    $v1,$t4
    li      $t9,DSC_GATE_CODE
    jr      $t9
     nop
    .else
    /* Select zero, one or two resident NOPs after the prime's dependent
       return. The target jump and timing stamps retain the original PCs. */
    jr      $v1
     nop
    .globl ivg_runway
ivg_runway:
    nop
    nop
    .endif
    .endif
.Lopen\@:
    .if \signal
    lui     $a3,0xa404
    ori     $t9,$zero,1
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    sw      $t9,16($a3)
    ori     $t9,$zero,0x400
    .globl isw_runway_branch, isw_runway
isw_runway_branch:
    b       isw_runway
     nop
    .rept ISW_CALIBRATION_NOPS
    nop
    .endr
isw_runway:
    .rept ISW_RUNWAY_NOPS
    nop
    .endr
    .endif
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    nop
    nop
    mfc0    $t8,$9
    nop
\offer:
    jalr    $a0
    .if \witness
     move   $a3,$zero     /* NOP control leaves the interior stamp zero. */
    .else
     nop
    .endif
\close:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    mfc0    $t2,$9
    .if \signal
    mfc0    $a3,$9
6:  subu    $t9,$a3,$t3
    sltiu   $t9,$t9,PSO_WAIT
    bnez    $t9,6b
     mfc0   $a3,$9
    sync
    .endif
    b       .Lreport\@
     nop
    .org \image+IVP_CODE_BYTES+\extra+\tail

    .endm
