    /* Pack each ring line's actual two tag-state bits into the witness.
       Invalidating a congruent line can write back, so do that before
       the pre-BANK polls. The live trace is uncached throughout. */
    .macro rwr_tags field,prepare=0
    li      $t7,0x20000000
    xor     $t7,$s2,$t7
    li      $t9,2*(RWR_WORDS-1)
    move    $t8,$zero
1:
    .if \prepare
    cache   0x01,0($t7)
    .endif
    cache   0x05,0($t7)
    nop
    nop
    mfc0    $t0,$28
    srl     $t0,$t0,6
    andi    $t0,$t0,3
    sllv    $t0,$t0,$t9
    or      $t8,$t8,$t0
    addiu   $t9,$t9,-2
    bgez    $t9,1b
     addiu  $t7,$t7,16
    sw      $t8,\field($s0)
    .endm

    .macro rrg_prime address,bit
    li      $t6,\address
    lw      $t7,0($t6)
    andi    $t9,$v1,\bit
    beqz    $t9,1f
     nop
    b       2f
     sw     $t7,0($t6)
1:  lw      $t7,0($t6)
    nop
2:
    .endm

    .macro rcd_body sampler,load,with_slots,data=RCS_DATA,own_strobe=0,ram_after=0,admission=0,pair=0,dirty=0,word_chain=0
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
    .if \ram_after || \pair || \word_chain
    sd      $gp,80($sp)
    .endif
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
    .if \ram_after
    lw      $gp,RMB_MEM_ENTRY($s0)
    .elseif \pair
    lw      $gp,RPA_ENTRY($s0)
    .elseif \word_chain
    lw      $gp,RWR_OBSERVER($s0)
    .endif
    .if \ram_after
    addiu   $t9,$a1,RMB_CODE_BYTES
    .elseif \pair
    addiu   $t9,$a1,RPA_CODE_BYTES
    .elseif \dirty
    addiu   $t9,$a1,RRG_CODE_BYTES
    .elseif \word_chain
    addiu   $t9,$a1,RWR_CODE_BYTES
    .else
    addiu   $t9,$a1,RCD_BYTES
    .endif
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t9,1b
     nop
    .if \word_chain
    rwr_tags RWR_PRE_TAGS,1
    li      $t7,RWR_SHAM
    lw      $t0,0($t7)
    or      $t0,$t0,$zero
    .else
    .if \pair
    /* Build the clean/dirty congruent states after saving the stack
       and warming the I-cache. Later data accesses are uncached or
       target one of these two disjoint D-cache indices. */
    lw      $t0,RPA_SETUP($s0)
    andi    $t1,$t0,RPA_COLD
    move    $t7,$s2
    li      $t6,RPA_VICTIM
    beqz    $t1,2f
     nop
    move    $t7,$t6
2:  lw      $t2,0($t7)
    or      $t2,$t2,$zero
    lw      $t2,16($t6)
    or      $t2,$t2,$zero
    andi    $t0,$t0,RPA_DIRTY
    li      $t2,RPA_VICTIM_DIRTY_WORD
    beqz    $t0,3f
     nop
    beqz    $t1,4f
     sw     $t2,28($t6)
    sw      $t2,12($t6)
4:  sync
3:  cache   0x05,16($s2)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,RPA_TAG2_BEFORE($s0)
    move    $t7,$s2
    .else
    li      $t7,\data
    lw      $t0,0($t7)
    /* A clean KSEG0 refill allocates 16 bytes. The KSEG1 word
       bypasses the D-cache (VR4300 UM §§5.4.3–4 and 11.3.2). */
    xori    $t5,$t5,2
    beqz    $t5,2f
     nop
    cache   0x11,0($t7)
2:
    .endif
    cache   0x05,0($t7)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,RCD_TAG_BEFORE($s0)
    .endif
    .if \dirty
    bal     .Lrrg_save\@
     nop
    .else
    sync
    mfc0    $k0,$9
    .endif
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
    .if \dirty
    /* Keep the same four instruction slots before the primer. The
       out-of-line scrub runs only after the last trace store. */
    bal     .Lrrg_state\@
     nop
    nop
    nop
    .else
    sw      $s6,RCD_EDGE($s0)
    .if \word_chain
    addiu   $s6,$s6,RWR_CONFIRM_AGE
    .else
    addiu   $s6,$s6,RCS_CONFIRM_AGE
    .endif
    .if \own_strobe
    addu    $s7,$s6,$a2
    .else
    addiu   $s7,$s6,RCS_PERIOD
    .endif
    sync
    .endif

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
    .if \dirty
    bal     .Lrrg_status\@
     addiu  $s4,$s4,-9
    .else
    addiu   $s4,$s4,-9
    sra     $t8,$s4,1
    .endif
    .if \word_chain
    addiu   $t0,$s6,-RWR_CONFIRM_AGE
    .else
    addiu   $t0,$s6,-RCS_CONFIRM_AGE
    .endif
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
    .if \ram_after
    /* The bank-placement scope patches these same two setup slots. */
    .globl rmb_ram_address
rmb_ram_address:
    lui     $a2,RMB_RAM_PORT >> 16
    ori     $a2,$a2,RMB_RAM_PORT & 0xffff
    .endif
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
    .elseif \admission
    /* The SW uses the arrived prime word as its input. The LW arms
       replace it at the same instruction slot. */
    move    $t3,$a1
    .else
    nop
    .endif
    mfc0    $t2,$9
\load:
    .if \pair
    /* 18 issued instruction slots match the DSR1 redirect route.
       The intervening instructions here are register-only. VR4300
       UM §§4.6.6–7, 11.3.2. A prefix repeats through the SW2 slot
       with a NOP installed there, so the timed pair needs no read
       between allocations. */
    sw      $t3,0($s2)
    or      $t3,$t3,$zero
    jr      $gp
     nop
    .space  4*(RPA_DSR_SLOTS-4+RPA_MAX_DWELL),0
    .globl rpa_second
rpa_second:
    sw      $t3,16($s2)
    or      $t3,$t3,$zero
    .else
    lw      $t3,0($s2)
    .if \word_chain
    /* The filled runway contains the same back-to-back dependent LW
       instructions as the #1211 ring, with optional register-only
       spacing after the first LW and an observer after the last. */
    .globl rwr_runway
rwr_runway:
    .space 4*RWR_RUNWAY,0
    .globl rwr_close
rwr_close:
    .elseif \own_strobe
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
    .endif
.Lrcd_close\@:
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9

    .if \ram_after
    /* Closing taps 0 and 2 have the same Count half. The RAM LW
       issues three clocks plus the runway length after tap 2.
       VR4300 UM §§6.3.3, 11.3.2. No data access intervenes. */
    jr      $gp
     nop
    .globl rmb_runway,rmb_ram_lw
rmb_runway:
    .space 4*RMB_PAD_MAX,0
rmb_ram_lw:
    lw      $gp,0($a2)
    or      $gp,$gp,$zero
    mfc0    $a0,$9
    nop
    nop
    mfc0    $s2,$9
    nop
    nop
    mfc0    $s4,$9
    .endif

    .if \dirty
    /* All trace stores wait until both confirmations and the post
       STATUS tap. Even an early quiet LW cannot dirty the target edge. */
    sync
    .elseif \admission
    sync
    mfc0    $v0,$9
    nop
    nop
    mfc0    $v1,$9
    nop
    nop
    mfc0    $t8,$9
    sw      $v0,ROS_RAM_SYNC($s0)
    sw      $v1,ROS_RAM_SYNC+4($s0)
    sw      $t8,ROS_RAM_SYNC+8($s0)
    .endif
    gate    $s6,$k0
    mfc0    $v0,$9
    lw      $v1,0($s1)
    mfc0    $t8,$9
    .if \dirty
    li      $s2,-1
    beq     $gp,$s2,.Lrrg_blind_post\@
     li     $s2,0xa4700000
    mfc0    $a0,$9
    lw      $s4,28($s2)
    b       .Lrrg_after_post\@
     mfc0   $s2,$9
.Lrrg_blind_post\@:
    move    $a0,$zero
    move    $s4,$zero
    move    $s2,$zero
.Lrrg_after_post\@:
    .endif
    .if \ram_after
    .globl rmb_next_gate
rmb_next_gate:
    b       .Lrmb_skip_next\@
     nop
    .endif
    gate    $s7,$k0
    mfc0    $a2,$9
    lw      $a3,0($s1)
    mfc0    $t9,$9
.Lrmb_skip_next\@:

    .if \dirty
    sw      $k1,RRG_PRE_STATUS($s0)
    sw      $gp,RRG_PRE_STATUS+4($s0)
    sw      $fp,RRG_PRE_STATUS+8($s0)
    sw      $a0,RRG_POST_STATUS($s0)
    sw      $s4,RRG_POST_STATUS+4($s0)
    sw      $s2,RRG_POST_STATUS+8($s0)
    .endif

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
    .if \ram_after
    sw      $a0,RMB_MEM_STAMP($s0)
    sw      $s2,RMB_MEM_STAMP+4($s0)
    sw      $s4,RMB_MEM_STAMP+8($s0)
    sw      $gp,RMB_MEM_VALUE($s0)
    move    $a0,$zero
    .globl rmb_next_store
rmb_next_store:
    b       .Lrmb_skip_store\@
     nop
    .endif
    sw      $a2,RCD_CONFIRM+12($s0)
    sw      $a3,RCD_CONFIRM+16($s0)
    sw      $t9,RCD_CONFIRM+20($s0)
    .if \ram_after
    /* Mark that the second confirmation, rather than the first,
       supplies the setup word for the first resumed poll. */
    ori     $a0,$zero,1
.Lrmb_skip_store\@:
    .endif
    .if \word_chain
    sw      $a0,RWR_RETURNED($s0)
    rwr_tags RWR_POST_TAGS
    .else
    li      $t7,\data
    cache   0x05,0($t7)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,RCD_TAG_AFTER($s0)
    .if \pair
    cache   0x05,16($t7)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,RPA_TAG2_AFTER($s0)
    .endif
    .endif

    .if \ram_after
    /* Start watching the very next opportunity after confirmation. */
    move    $k0,$v0
    beqz    $a0,.Lrmb_start_poll\@
     move   $k1,$v1
    .endif
    move    $k0,$a2
    move    $k1,$a3
.Lrmb_start_poll\@:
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
    .if \ram_after || \pair || \dirty || \word_chain
    ld      $gp,80($sp)
    .endif
    .if \dirty
    ld      $fp,88($sp)
    .endif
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
    .if \dirty
.Lrrg_save\@:
    sd      $gp,80($sp)
    sd      $fp,88($sp)
    sync
    jr      $ra
     mfc0   $k0,$9
.Lrrg_state\@:
    sw      $s6,RCD_EDGE($s0)
    addiu   $s6,$s6,RCS_CONFIRM_AGE
    addu    $s7,$s6,$a2
    sync
    lw      $v1,RRG_CONFIG($s0)
    andi    $t9,$v1,RRG_LEGACY
    bnez    $t9,.Lrrg_ready\@
     nop
    /* Read two distinct pages in each 1 MiB address interval so the
       second necessarily replaces any row left by setup or tracing. */
    li      $t0,0xa00b3000
    lui     $t1,0x10
    li      $t2,8
1:  lw      $t7,0($t0)
    lw      $t7,0x800($t0)
    addiu   $t2,$t2,-1
    bnez    $t2,1b
     addu   $t0,$t0,$t1
    rrg_prime RRG_EVEN_WORD,RRG_EVEN_BIT
    rrg_prime RRG_PEER_WORD,RRG_PEER_BIT
    rrg_prime RRG_TARGET_WORD,RRG_TARGET_BIT
    sync
.Lrrg_ready\@:
    jr      $ra
     nop
.Lrrg_status\@:
    andi    $t9,$v1,RRG_BLIND
    bnez    $t9,.Lrrg_blind_pre\@
     lui    $t9,0xa470
    mfc0    $k1,$9
    lw      $gp,28($t9)
    b       .Lrrg_status_done\@
     mfc0   $fp,$9
.Lrrg_blind_pre\@:
    move    $k1,$zero
    li      $gp,-1
    move    $fp,$zero
.Lrrg_status_done\@:
    jr      $ra
     sra    $t8,$s4,1
    .endif
    rcs_edge .Lrcd_edge\@,.Lrcd_return\@,\ram_after
    .if \ram_after
    .org \sampler+RMB_CODE_BYTES
    .elseif \pair
    .org \sampler+RPA_CODE_BYTES
    .elseif \dirty
    .org \sampler+RRG_CODE_BYTES
    .elseif \word_chain
    .org \sampler+RWR_CODE_BYTES
    .else
    .org \sampler+RCD_BYTES
    .endif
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

    /* Both the RI collision and refresh contention overlays copy this image. */
    .pushsection .rodata.ri_collision_ram_marker,"a",@progbits
    rcd_body ros_ram_sampler,ros_ram_op,0,RCS_DATA,1,0,1
    .popsection
    rcd_body rrg_sampler,rrg_load,0,RCS_DATA,1,0,1,0,1
    .globl ros_ram_store
ros_ram_store:
    sw      $t3,0($s2)
    .globl ros_no_load
ros_no_load:
    or      $t3,$a1,$zero

    rcd_body rmb_sampler,rmb_register_lw,0,RBH_DATA,1,1
    .balign 32
    .globl rmb_end,rmb_register_sham,rmb_ram_sham,rmb_short_poll,rmb_begin_next
rmb_end:
rmb_begin_next:
    nop
rmb_register_sham:
    or      $t3,$a1,$zero
rmb_ram_sham:
    or      $gp,$zero,$zero
rmb_short_poll:
    b       1f
     nop
    nop
    nop
1:

    rcd_body rpa_sampler,rpa_first,0,RCS_DATA,1,0,1,1
    .globl rpa_sham
rpa_sham:
    nop

    /* Keep the word-train image with refresh contention. */
    .pushsection .rodata.refresh_word_handoff,"a",@progbits
    rcd_body rwr_sampler,rwr_first,0,RWR_RING,1,0,1,0,0,1
    .globl rwr_instructions
rwr_instructions:
    lw      $t3,0($t3)
    or      $t3,$t3,$zero
    lw      $a0,0($gp)
    or      $a0,$a0,$zero
    .popsection
