    .macro rcd_body sampler,load,with_slots,data=RCS_DATA,own_strobe=0
    .balign 32
    .globl \sampler, \load
\sampler:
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
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,72($sp)
    sw      $t1,76($sp)
    move    $s0,$a0
    li      $s1,0xa4700010
    lw      $s2,RCD_PORT($s0)
    lw      $s3,RCD_BANK($s0)
    lw      $s4,RCD_OFFSET($s0)
    lw      $s5,RCD_PRIME_PORT($s0)
    lw      $a0,RCD_ORIGIN($s0)
    lw      $a3,RCD_PHASE($s0)
    lw      $t5,RCD_KIND($s0)
    .if \own_strobe
    lw      $a2,RCD_SLOT_VALUE($s0) /* nominal Count per line */
    .endif
    addiu   $t9,$a1,RCD_BYTES
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t9,1b
     nop
    li      $t7,\data
    lw      $t0,0($t7)
    /* A clean KSEG0 refill allocates 16 bytes. The KSEG1 word
       bypasses the D-cache (VR4300 UM §§5.4.3–4 and 11.3.2). */
    xori    $t5,$t5,2
    beqz    $t5,2f
     nop
    cache   0x11,0($t7)
2:  cache   0x05,0($t7)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,RCD_TAG_BEFORE($s0)
    sync
    mfc0    $k0,$9
    lw      $k1,0($s1)
    .if \own_strobe
    bal     .Lrcd_edge\@
     nop
    .endif
.Lrcd_align\@:
    bal     .Lrcd_edge\@
     nop
    lui     $t7,1
    and     $t7,$t1,$t7
    bne     $t7,$s3,.Lrcd_align\@
     nop
    record  RCD_PRE
    bal     .Lrcd_edge\@
     nop
    record  RCD_PRE+12
    bal     .Lrcd_edge\@
     nop
    record  RCD_PRE+24
    bal     .Lrcd_edge\@
     nop
    record  RCD_PRE+36

    subu    $t2,$t2,$t0
    srl     $t2,$t2,1
    addu    $t2,$t2,$t0
    .if \own_strobe
    addu    $s6,$t2,$a2
    addiu   $t8,$s6,-600
    .else
    addiu   $s6,$t2,RCS_PERIOD
    addu    $s4,$s4,$s6
    addiu   $t8,$s6,-RCD_PRIME_LEAD
    .endif
    sw      $s6,RCD_EDGE($s0)
    addiu   $s6,$s6,RCS_CONFIRM_AGE
    .if \own_strobe
    addu    $s7,$s6,$a2
    .else
    addiu   $s7,$s6,RCS_PERIOD
    .endif
    sync

    /* Prime after the preceding BANK samples. From this read through
       the timed demand and both RI confirmations, use registers only. */
    gate    $t8,$t0
    mfc0    $s3,$9
    lw      $a1,0($s5)
    or      $a1,$a1,$zero
    mfc0    $s5,$9
    .if \own_strobe
    /* The signed CPU-clock offset names the LW issue, nine clocks
       after the first Count read. Round forward by at most five
       clocks to the requested DPC-relative issue phase. */
    addiu   $s4,$s4,-9
    sra     $t8,$s4,1
    addiu   $t0,$s6,-RCS_CONFIRM_AGE
    addu    $t8,$t8,$t0
    andi    $v1,$s4,1
    subu    $t7,$t8,$a0
    fold    16,0xffff
    fold    8,0xff
    fold    4,0xf
    fold    2,3
    fold    2,3
    fold    2,3
    reduce  3
    sll     $t7,$t7,1
    addu    $t7,$t7,$v1
    addiu   $t7,$t7,3
    reduce  6
    subu    $t7,$a3,$t7
    addiu   $t7,$t7,6
    reduce  6
    addu    $v1,$v1,$t7
    srl     $v0,$v1,1
    addu    $v0,$v0,$t8
    andi    $v1,$v1,1
    bal     .Lrcd_exact\@
     nop
    .else
    bal     3f
     nop
3:  addiu   $t9,$ra,.Lrcd_pad\@-3b+20
    accu_count_phase_jump $a0
.Lrcd_pad\@:
    .space 20,0
    b       .Lrcd_aligned\@
     nop
.Lrcd_aligned\@:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    addiu   $s4,$s4,-7
    nop
    nop
.Lrcd_wait\@:
    mfc0    $t8,$9
    nop
    nop
    subu    $t8,$t8,$s4
    bltz    $t8,.Lrcd_wait\@
     nop
    .endif

    /* Same issue PC, dependency and timestamp schedule for all three
       arms. Count advances at half the CPU clock (VR4300 UM §6.3.3). */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    .if \with_slots
    /* Give an early consumer a distinct stale value. The independent
       source is the third argument, kept in $a2 through the window. */
    move    $t3,$zero
    .else
    nop
    .endif
    mfc0    $t2,$9
\load:
    lw      $t3,0($s2)
    .if \own_strobe
    or      $t3,$t3,$zero
    .elseif \with_slots
    .globl rdb_branch
rdb_branch:
    bne     $t3,$zero,.Lrcd_close\@
     or     $a0,$t3,$zero
    /* A surprisingly untaken branch invalidates the slot witness. */
    move    $a0,$zero
    .else
    bnez    $t3,.Lrcd_close\@
     or     $t3,$t3,$zero
    .endif
.Lrcd_close\@:
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9

    gate    $s6,$k0
    mfc0    $v0,$9
    lw      $v1,0($s1)
    mfc0    $t8,$9
    gate    $s7,$k0
    mfc0    $a2,$9
    lw      $a3,0($s1)
    mfc0    $t9,$9

    record  RCD_STAMP
    sw      $t4,RCD_STAMP+12($s0)
    sw      $t5,RCD_STAMP+16($s0)
    sw      $t6,RCD_STAMP+20($s0)
    sw      $t3,RCD_VALUE($s0)
    .if \with_slots
    sw      $a0,RCD_SLOT_VALUE($s0)
    .endif
    sw      $s3,RCD_PRIME($s0)
    sw      $a1,RCD_PRIME+4($s0)
    sw      $s5,RCD_PRIME+8($s0)
    sw      $v0,RCD_CONFIRM($s0)
    sw      $v1,RCD_CONFIRM+4($s0)
    sw      $t8,RCD_CONFIRM+8($s0)
    sw      $a2,RCD_CONFIRM+12($s0)
    sw      $a3,RCD_CONFIRM+16($s0)
    sw      $t9,RCD_CONFIRM+20($s0)
    li      $t7,\data
    cache   0x05,0($t7)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,RCD_TAG_AFTER($s0)

    move    $k0,$a2
    move    $k1,$a3
    bal     .Lrcd_edge\@
     nop
    record  RCD_POST
    bal     .Lrcd_edge\@
     nop
    record  RCD_POST+12
    bal     .Lrcd_edge\@
     nop
    record  RCD_POST+24
    li      $t0,1
    sw      $t0,RCD_STAGE($s0)
.Lrcd_return\@:
    lw      $t0,72($sp)
    lw      $t1,76($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    jr      $ra
     addiu  $sp,$sp,96

    .if \own_strobe
    /* From the first Count tap to the first instruction after return
       is 21 CPU clocks plus the selected register-only delay. */
.Lrcd_exact\@:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    subu    $t1,$t1,$t0
    addiu   $t1,$t1,-1
    subu    $t0,$v0,$t0
    sll     $t0,$t0,1
    addu    $t0,$t0,$v1
    subu    $t0,$t0,$t1
    addiu   $t0,$t0,-21
    bltz    $t0,.Lrcd_return\@
     andi   $t1,$t0,1
    srl     $t0,$t0,1
    beqz    $t1,1f
     nop
    nop
1:  bnez    $t0,1b
     addiu  $t0,$t0,-1
    jr      $ra
     nop
    .endif
    rcs_edge .Lrcd_edge\@,.Lrcd_return\@
    .org \sampler+RCD_BYTES
    .endm

    rcd_body rcd_sampler,rcd_load,0
    rcd_body rdb_sampler,rdb_load,1

    .macro rdb_branch_word op,left,right
    \op    \left,\right,1f
     nop
    nop
1:
    .endm

    .globl rdb_branches, rdb_slots
rdb_branches:
    /* The branch skips its delay slot and one fall-through instruction
       to the closing triplet. Install only the first instruction. */
    rdb_branch_word bne,$a2,$zero
    rdb_branch_word bne,$t3,$zero
    rdb_branch_word beq,$a2,$a2
    rdb_branch_word beq,$t3,$a2
rdb_slots:
    or      $a0,$a2,$zero
    or      $a0,$t3,$zero

    rcd_body rbh_sampler,rbh_load,0,RBH_DATA
    rcd_body ros_sampler,ros_load,0,RBH_DATA,1
    .globl ros_no_load
ros_no_load:
    or      $t3,$a1,$zero
