    /* Use the unchanged raster offer prefix. Each visit has one observer. */
#ifdef ACCU_LOADBLOCK_HORIZONTAL
    move    $s2,$t7
#else
    lw      $s2,RIGHT_EDGE_OBSERVER($a0)
#endif
    beqz    $s2,.Lright_early
    .globl accu_right_edge_pre_tap
accu_right_edge_pre_tap:
     nop
    addiu   $t0,$a2,RIGHT_EDGE_STEP
    .globl accu_right_edge_limit
accu_right_edge_limit:
    li      $s5,RIGHT_EDGE_LIMIT
    move    $t6,$a1
    move    $t7,$zero
    move    $v0,$zero
.Lright_wait:
    mfc0    $t1,$9
    subu    $t9,$t1,$t0
    bltz    $t9,.Lright_wait
     nop
    addiu   $t9,$s2,-RIGHT_EDGE_CURRENT
    beqz    $t9,.Lright_current
     mfc0   $t1,$9
    lw      $t3,8($s4)
    mfc0    $t5,$9
    andi    $t4,$t3,0x20
    b       .Lright_check
     xori   $t4,$t4,0x20
.Lright_current:
    lw      $t3,8($s3)
    mfc0    $t5,$9
    xor     $t4,$t3,$s1
.Lright_check:
    addiu   $v0,$v0,1
    beqz    $t4,.Lright_seen
     nop
    move    $t6,$t1
    move    $t7,$t3
    addiu   $t0,$t0,RIGHT_EDGE_STEP
    subu    $t9,$t0,$a2
    sltu    $t9,$t9,$s5
    bnez    $t9,.Lright_wait
     nop
    b       .Lright_done
     nop
.Lright_seen:
    addiu   $t9,$s2,-RIGHT_EDGE_CURRENT
    bnez    $t9,.Lright_irq
     nop
    sw      $t6,RASTER_CURSOR_LO($a0)
    sw      $t5,RASTER_CURSOR_HI($a0)
    sw      $t7,RASTER_LAST_ACTIVE($a0)
    b       .Lright_done
     sw     $t3,RASTER_CURRENT($a0)
.Lright_irq:
    sw      $t6,RASTER_IRQ_LO($a0)
    sw      $t5,RASTER_IRQ_HI($a0)
    b       .Lright_done
     sw     $t3,RASTER_MI($a0)

#ifdef ACCU_LOADBLOCK_HORIZONTAL
.Lright_early:
    /* TMEM-only visit: let the upload settle without a CURRENT, STATUS
       or MI read, or a return to C, during service. */
    li      $t0,LB_HORIZONTAL_SETTLE
1:  mfc0    $t1,$9
    subu    $t1,$t1,$a2
    sltu    $t1,$t1,$t0
    bnez    $t1,1b
     nop
    addiu   $v0,$zero,1
#else
    .macro right_cut age, opening, value, closing, slot
    addiu   $t0,$a2,\age
1:  mfc0    $t8,$9
    subu    $t9,$t8,$t0
    bltz    $t9,1b
     nop
    mfc0    \opening,$9
    .globl \slot
\slot:
    lw      \value,8($s3)
    mfc0    \closing,$9
    .endm
.Lright_early:
    right_cut RIGHT_EDGE_CUT_1,$t1,$t2,$t3,accu_right_edge_cut_1_read
    right_cut RIGHT_EDGE_CUT_2,$t4,$t5,$t6,accu_right_edge_cut_2_read
    sw      $t1,FOOTPRINT_CUT1+0($a0)
    sw      $t3,FOOTPRINT_CUT1+4($a0)
    .globl accu_right_edge_cut_1_save
accu_right_edge_cut_1_save:
    sw      $t2,FOOTPRINT_CUT1+8($a0)
    sw      $t4,FOOTPRINT_CUT2+0($a0)
    sw      $t6,FOOTPRINT_CUT2+4($a0)
    .globl accu_right_edge_cut_2_save
accu_right_edge_cut_2_save:
    sw      $t5,FOOTPRINT_CUT2+8($a0)
    addiu   $v0,$zero,2
#endif
.Lright_done:
#ifdef ACCU_LOADBLOCK_HORIZONTAL
    sw      $s6,RASTER_EDGE_LO($a0)
    sw      $s7,RASTER_EDGE_HI($a0)
    sw      $s0,LB_BEAM_LATE_MI($a0)
#endif
    sw      $a1,RASTER_OFFER_LO($a0)
    sw      $a2,RASTER_OFFER_HI($a0)
    sw      $a3,RASTER_BEAM($a0)
    sw      $v0,RASTER_POLLS($a0)
