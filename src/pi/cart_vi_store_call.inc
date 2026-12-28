    .macro cvs_call runner,anchor=0,landing=0
    .globl \runner,\runner\()_end
\runner:
    addiu   $sp,$sp,-96
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    sd      $s8,72($sp)
    sd      $gp,80($sp)
    move    $s0,$a0
    move    $a0,$a1
    lw      $a2,CVS_ORIGIN($s0)
    lw      $a3,CVS_PHASE($s0)
    .if !\anchor
    lw      $s1,CVS_ADDRS+0($s0)
    .endif
    lw      $s2,CVS_ADDRS+4($s0)
    .if !\anchor
    lw      $s3,CVS_ADDRS+8($s0)
    lw      $s4,CVS_ADDRS+12($s0)
    .endif
    lw      $s8,CVS_VALUES+0($s0)
    lw      $gp,CVS_VALUES+4($s0)
    .if !\anchor
    lw      $t5,CVS_VALUES+8($s0)
    lw      $t8,CVS_VALUES+12($s0)
    .endif
    lw      $a1,CVS_ENTRY($s0)
    .if \landing
    lw      $s1,CLO_REDIRECT($s0)
    lw      $s4,CLO_HOT_PAD($s0)
    .endif
    nop

    /* Warm the same code lines for both issuers. No stack access falls
       between these fills and the final Count triplet. */
    .if \anchor
    lw      $t0,CVS_WORK_BYTES($s0)
    lw      $t0,CVS_WORK_BYTES+16($s0)
    .endif
    li      $t0,CPW_CODE
    .if \landing
    cache   0x14,CLO_EDGE_COPY_OFF($t0)
    cache   0x14,CLO_EDGE_COPY_OFF+32($t0)
    .else
    cache   0x14,CPW_COPY_OFF($t0)
    cache   0x14,CPW_COPY_OFF+32($t0)
    .endif
    addiu   $t1,$t0,\runner\()_end-\runner
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    sru_refresh_poll
    beqz    $v1,.Lcvs_unwind\@
     move   $s5,$v0
    move    $s6,$t7
    lw      $s7,16($t9)
    addiu   $t2,$s6,CDS_AGE
2:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,2b
     nop
    .if \anchor
    /* Take the same cached reference on both sides. The references
       use the same gated phase and run outside the body's enclosure. */
    move    $s3,$a0
    bal     .Lcvs_reference\@
     addiu  $a0,$s0,CVS_WORK_BYTES
    move    $a0,$s3
    lw      $a3,CVS_PHASE($s0)
    sync
    .endif
    lui     $t9,CPW_CODE>>16
    ori     $t9,$t9,(CPW_CODE & 0xffff)+(.Lcvs_gate\@-\runner)+20
    accu_count_phase_jump $a2
.Lcvs_gate\@:
    .space 20,0
    b       .Lcvs_open\@
     nop
    .balign 32
.Lcvs_open\@:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t3,$9
    jalr    $a1
    .if \landing
     move   $a2,$gp
    .else
     nop
    .endif
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9

    lui     $t9,0xa470
    lw      $t9,16($t9)
    or      $t9,$t9,$zero
    mfc0    $t8,$9
    sw      $t0,CVS_OPEN+0($s0)
    sw      $t1,CVS_OPEN+4($s0)
    sw      $t3,CVS_OPEN+8($s0)
    sw      $t5,CVS_CLOSE+0($s0)
    sw      $t6,CVS_CLOSE+4($s0)
    sw      $t7,CVS_CLOSE+8($s0)
    sw      $t2,CVS_TAPS+0($s0)
    sw      $t4,CVS_TAPS+4($s0)
    sw      $s5,CVS_EDGE+0($s0)
    sw      $s6,CVS_EDGE+4($s0)
    sw      $s7,CVS_RI+0($s0)
    sw      $t9,CVS_RI+4($s0)
    sw      $t8,CVS_AFTER($s0)
    sw      $v0,CVS_READS+0($s0)
    sw      $v1,CVS_READS+4($s0)
    sw      $a2,CVS_READS+8($s0)
    sw      $a3,CVS_READS+12($s0)
    .if \anchor
    lw      $a2,CVS_ORIGIN($s0)
    bal     .Lcvs_reference\@
     addiu  $a0,$s0,CVS_WORK_BYTES+16
    .endif
.Lcvs_unwind\@:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    ld      $s8,72($sp)
    ld      $gp,80($sp)
    jr      $ra
     addiu  $sp,$sp,96
    .if \anchor
.Lcvs_reference\@:
    move    $a3,$zero
    lui     $v1,0xa410
    lui     $t9,CPW_CODE>>16
    ori     $t9,$t9,(CPW_CODE & 0xffff)+(.Lcvs_ref_gate\@-\runner)+20
    accu_count_phase_jump $a2
.Lcvs_ref_gate\@:
    .space 20,0
    b       .Lcvs_ref_open\@
     nop
.Lcvs_ref_open\@:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t3,$9
    lw      $t1,16($v1)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    sw      $t0,0($a0)
    sw      $t1,4($a0)
    sw      $t3,12($a0)
    jr      $ra
     sw     $t2,8($a0)
    .endif
    .if \landing
    /* Twelve executed words from the body entry through the pad's JR
       slot in every form. Stamp the first warm instruction before
       the compensating NOPs. The runner warms all three pad lines. */
    .org \runner+CLO_PAD_OFFSET
    .irp padding,5,3,2
    mfc0    $t4,$9
    .rept \padding
    nop
    .endr
    jr      $ra
     nop
    .balign CLO_PAD_STRIDE
    .endr
    .endif
    .balign 32
\runner\()_end:
    .endm

