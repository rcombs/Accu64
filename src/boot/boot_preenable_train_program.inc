/* The fixed images run before RDRAM calibration. Each body keeps all
   Count taps in registers until its final stamp. The two entry PCs
   differ in word alignment and the first two passes exchange bodies
   at each nominal phase. Count increments every two CPU clocks
   (VR4300 User's Manual, §6.3.3). */
    .section .rodata.accu_boot_divider,"a",@progbits
    .balign 32
    .globl bht_train,bht_train_end
bht_train:
    addiu   $sp,$sp,-48
    sw      $ra,0($sp)
    sw      $s0,4($sp)
    sw      $s1,8($sp)
    sw      $s2,12($sp)
    sw      $s3,16($sp)
    sw      $s4,20($sp)
    sw      $s5,24($sp)
    sw      $s6,28($sp)
    sw      $s7,32($sp)
    sw      $gp,36($sp)
    sw      $zero,40($sp)              /* Next sparse exception. */
    move    $s0,$a0
    move    $s3,$a1
    move    $s2,$zero
    lui     $s5,CCH_WORK>>16
    ori     $s5,$s5,CCH_WORK&0xffff
    li      $t0,BHT_FORMAT_MAGIC
    sw      $t0,BHT_FORMAT($s0)
    ori     $t0,$zero,BHT_VISITS
    sw      $t0,BHT_FOCUS($s0)
    lui     $t0,BHT_TRAIN>>16
    ori     $t1,$t0,(BHT_TRAIN&0xffff)+(.Lbht_even-bht_train)+BHT_REFINE_PITCH
    ori     $t2,$t0,(BHT_TRAIN&0xffff)+(.Lbht_odd-bht_train)
    sw      $t1,BHT_PCS($s0)
    sw      $t2,BHT_PCS+4($s0)
    mfc0    $s1,$9
    addiu   $s1,$s1,2*BHE_PERIOD
    sw      $s1,BTF_COLD_CENTER($s0)
.Lbht_visit:
    move    $a0,$s0
    move    $a1,$s2
    move    $a2,$s3
    move    $a3,$s1
    lui     $t9,BHT_AIM_CODE>>16
    ori     $t9,$t9,BHT_AIM_CODE&0xffff
    jalr    $t9
     nop
    move    $s7,$v0
    sw      $s7,44($sp)
    lui     $t9,BHT_TRAIN>>16
    andi    $t0,$s2,1
    bnez    $t0,1f
     ori    $t8,$t9,(BHT_TRAIN&0xffff)+(.Lbht_odd-bht_train)
    ori     $t8,$t9,(BHT_TRAIN&0xffff)+(.Lbht_even-bht_train)
1:  mfc0    $t0,$9
    subu    $t0,$t0,$s7
    bltz    $t0,1b
     nop
    mfc0    $s4,$9
    jalr    $t8
     nop

    /* One byte per observed launch displacement. A quiet visit has
       no exception records. Each other interval is retained in full,
       including either bookend, shortened gaps and redistributions. */
    lw      $s7,44($sp)
    subu    $t6,$s4,$s7
    sltiu   $t7,$t6,256
    beqz    $t7,.Lbht_bad
     srl    $t8,$s2,2
    sll     $t8,$t8,2
    addu    $t8,$t8,$s0
    andi    $t3,$s2,3
    beqz    $t3,1f
     move   $t7,$zero
    lw      $t7,BHT_LAUNCH($t8)
1:  sll     $t3,$t3,3
    sllv    $t6,$t6,$t3
    or      $t7,$t7,$t6
    sw      $t7,BHT_LAUNCH($t8)

    /* The reciprocal pass uses the actual projected first taps of
       the blind forward slots, including any entry-gap variation. */
    lw      $a1,0($s5)
    sltiu   $t7,$s2,BHT_BLIND/2
    beqz    $t7,2f
     sll    $t8,$s2,2
    lui     $t9,BHT_FIRST_TAPS>>16
    ori     $t9,$t9,BHT_FIRST_TAPS&0xffff
    addu    $t8,$t8,$t9
    subu    $t7,$a1,$s1
    sw      $t7,0($t8)
2:  move    $t0,$s4
    move    $t1,$s5
    move    $t3,$zero
    move    $a0,$zero                  /* First positive interior opening. */
    lw      $t9,40($sp)
3:  lw      $t5,0($t1)
    subu    $t6,$t5,$t0
    ori     $t7,$zero,45
    beqz    $t3,4f
     ori    $v1,$zero,BHT_TAPS
    beq     $t3,$v1,4f
     ori    $t7,$zero,30
    ori     $t7,$zero,15
    sltiu   $t4,$t6,16
    bnez    $t4,4f
     nop
    bnez    $a0,4f
     nop
    move    $a0,$t0
4:  beq     $t6,$t7,5f
     sltiu  $t4,$t6,256
    beqz    $t4,.Lbht_bad
     sltiu  $t4,$t9,BHT_ANOMALIES
    beqz    $t4,.Lbht_bad
     sll    $a2,$t9,2
    addu    $a2,$a2,$s0
    sll     $t4,$s2,16
    sll     $t7,$t3,8
    or      $t4,$t4,$t7
    or      $t4,$t4,$t6
    sw      $t4,BHT_EXCEPT($a2)
    addiu   $t9,$t9,1
5:  beq     $t3,$v1,.Lbht_focus
     addiu  $t3,$t3,1
    move    $t0,$t5
    b       3b
     addiu  $t1,$t1,4

.Lbht_focus:
    sw      $t9,40($sp)
    /* Use the first net-positive interior response to center later
       cuts. A zero-sum redistribution or a bookend alone cannot aim
       the fine run. The first two whole-line passes always complete. */
    subu    $t7,$t0,$a1
    sltiu   $t7,$t7,15*(BHT_TAPS-1)+1
    bnez    $t7,.Lbht_next
     lw     $t0,BHT_FOCUS($s0)
    ori     $t1,$zero,BHT_VISITS
    bne     $t0,$t1,.Lbht_next
     addiu  $t0,$s2,1
    sltiu   $t1,$t0,BHT_BLIND
    beqz    $t1,6f
     subu   $t2,$s7,$s1
    ori     $t0,$zero,BHT_BLIND
6:  sw      $t0,BHT_FOCUS($s0)
    subu    $a0,$a0,$a1
    addu    $t2,$t2,$a0
    addiu   $t2,$t2,8-142
    sw      $t2,BTF_COLD_AIM($s0)
.Lbht_next:
    addiu   $s2,$s2,1
    sltiu   $t0,$s2,BHT_VISITS
    beqz    $t0,.Lbht_end
     addiu  $s1,$s1,BHT_PITCH*BHE_PERIOD
    sltiu   $t0,$s2,BHT_BLIND+1
    bnez    $t0,.Lbht_visit
     nop
    /* Rotate the expected edge residue. A multiple of three lines
       would keep it fixed against the observed SP issue grid. */
    b       .Lbht_visit
     addiu  $s1,$s1,(BHT_REFINE_PITCH-BHT_PITCH)*BHE_PERIOD
.Lbht_bad:
    ori     $t0,$zero,2
    sw      $t0,BTF_COLD_FLAGS($s0)
    addiu   $t1,$s0,BTF_COLD_ROWS+4*(BHT_CAPACITY-BHT_TAPS-2)
    sw      $s4,0($t1)
    addiu   $t1,$t1,4
    addiu   $t2,$s5,4*(BHT_TAPS+1)
1:  lw      $t0,0($s5)
    sw      $t0,0($t1)
    addiu   $s5,$s5,4
    bne     $s5,$t2,1b
     addiu  $t1,$t1,4
.Lbht_end:
    sw      $s2,BTF_COLD_DONE($s0)
    lw      $t9,40($sp)
    sw      $t9,BHT_NEXCEPT($s0)
    lw      $ra,0($sp)
    lw      $s0,4($sp)
    lw      $s1,8($sp)
    lw      $s2,12($sp)
    lw      $s3,16($sp)
    lw      $s4,20($sp)
    lw      $s5,24($sp)
    lw      $s6,28($sp)
    lw      $s7,32($sp)
    lw      $gp,36($sp)
    jr      $ra
     addiu  $sp,$sp,48

    .macro bht_count_body
    .irp reg,t0,t1,t2,t3,t4,t5,t6,t7,t8,t9,a0,a1,a2,a3,v0,v1,k0,k1,s6,s7
    mfc0    $\reg,$9
    .endr
    b       .Lbht_store
     mfc0   $gp,$9
    .endm

    .balign 32
.Lbht_even:
    bht_count_body
    .balign 32
    nop
.Lbht_odd:
    bht_count_body

.Lbht_store:
    .set bht_saved,0
    .irp reg,t0,t1,t2,t3,t4,t5,t6,t7,t8,t9,a0,a1,a2,a3,v0,v1,k0,k1,s6,s7,gp
    sw      $\reg,bht_saved($s5)
    .set bht_saved,bht_saved+4
    .endr
    jr      $ra
     nop
bht_train_end:
    /* A backwards .org is an assembly error. The caller preserves
       the timer image and restores it before calibration. */
    .org bht_train + ACCU_IPL3_DIVIDER_MANUAL_IMEM - BHT_TRAIN

    .balign 32
    .globl bht_aim_image,bht_aim_end
bht_aim_image:
    sltiu   $t0,$a1,BHT_BLIND
    beqz    $t0,.Lbht_aim_later
     sltiu  $t0,$a1,BHT_BLIND/2
    bnez    $t0,1f
     move   $t1,$a1
    addiu   $t1,$zero,BHT_BLIND-1
    subu    $t1,$t1,$a1             /* Corresponding first-pass visit. */
1:  beqz    $a2,2f
     move   $t2,$t1
    addiu   $t2,$zero,BHT_BLIND/2-1
    subu    $t2,$t2,$t1
2:  ori     $t3,$zero,BHT_STEP
    multu   $t2,$t3
    mflo    $v0
    bnez    $t0,.Lbht_aim_end
     nop

    /* Midpoint of adjacent measured first-pass phases. The wrap
       between the final and first slot spans one nominal line. */
    addiu   $t3,$zero,1
    beqz    $a2,3f
     nop
    addiu   $t3,$zero,-1
3:  addu    $t4,$t1,$t3
    addiu   $t5,$zero,BHT_BLIND/2-1
    bne     $t2,$t5,5f
     move   $t6,$zero
    beqz    $a2,4f
     ori    $t6,$zero,BHE_PERIOD
    b       5f
     move   $t4,$t5
4:  move    $t4,$zero
5:  lui     $t0,BHT_FIRST_TAPS>>16
    ori     $t0,$t0,BHT_FIRST_TAPS&0xffff
    sll     $t1,$t1,2
    addu    $t1,$t1,$t0
    lw      $t2,0($t1)
    sll     $t4,$t4,2
    addu    $t4,$t4,$t0
    lw      $t7,0($t4)
    subu    $t7,$t7,$t2
    addu    $t7,$t7,$t6
    addiu   $t0,$t7,-1
    sltiu   $t0,$t0,2*BHT_STEP
    bnez    $t0,6f
     nop
    ori     $t7,$zero,BHT_STEP
6:  srl     $t7,$t7,1
    b       .Lbht_aim_end
     addu   $v0,$v0,$t7
.Lbht_aim_later:
    lw      $t0,BHT_FOCUS($a0)
    sltu    $t1,$a1,$t0
    bnez    $t1,.Lbht_aim_blind
     ori    $t3,$zero,12
    subu    $t2,$a1,$t0
    divu    $zero,$t2,$t3
    mflo    $t0
    mfhi    $t2
    andi    $t0,$t0,1
    xor     $t0,$t0,$a2
    beqz    $t0,1f
     addiu  $t1,$zero,11
    subu    $t2,$t1,$t2
1:  sll     $t3,$t2,3
    subu    $t3,$t3,$t2
    lw      $v0,BTF_COLD_AIM($a0)
    addiu   $t3,$t3,-38
    b       .Lbht_aim_end
     addu   $v0,$v0,$t3
.Lbht_aim_blind:
    /* Continue complete sweeps if the early rotations had no hit.
       Walk the slot positions between traversals and reverse order
       on alternate traversals instead of repeating a nominal phase. */
    addiu   $t2,$a1,-BHT_BLIND
    ori     $t3,$zero,BHT_BLIND/2
    divu    $zero,$t2,$t3
    mflo    $t0
    mfhi    $t2
    andi    $t1,$t0,1
    xor     $t1,$t1,$a2
    beqz    $t1,2f
     addiu  $t1,$zero,BHT_BLIND/2-1
    subu    $t2,$t1,$t2
2:  ori     $t3,$zero,37
    multu   $t0,$t3
    mflo    $t0
    addiu   $t0,$t0,53
    ori     $t3,$zero,BHT_STEP
    divu    $zero,$t0,$t3
    mfhi    $t0
    multu   $t2,$t3
    mflo    $v0
    addu    $v0,$v0,$t0
.Lbht_aim_end:
    jr      $ra
     addu   $v0,$v0,$a3
bht_aim_end:
    .org bht_aim_image + CCH_TRACE - BHT_AIM_CODE
