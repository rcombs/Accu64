    .balign 32
    .globl gso_caller,gso_caller_end,gso_cache_size
gso_caller:
    daddiu  $sp,$sp,-96
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    sd      $gp,72($sp)
    sd      $fp,80($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,88($sp)
    sw      $t1,92($sp)

    li      $t0,GSO_CALLER
    addiu   $t1,$t0,gso_caller_end-gso_caller
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    li      $t0,SLR_CACHED
gso_cache_size:
    addiu   $t1,$t0,gso_end-gso_worker
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    /* The last recovery word shares its line with the visit's
       warmed trace, separate from the saved stack frame. */
    move    $t0,$a0
    addiu   $t1,$a0,(GSO_TRACE_BYTES+15)&~15
1:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,1b
     nop
    li      $t0,SUL_LINE
    cache   0x14,0($t0)
    cache   0x14,32($t0)
    lw      $t1,SUL_STATE($a0)
    beqz    $t1,2f
     nop
    cache   0x10,32($t0)
2:  sul_tags SUL_TAG_BEFORE

    li      $s0,DLH_PIF
    li      $s1,DLH_RI
    lw      $a2,GSO_SIGNATURES($a0)
    lw      $a3,GSO_SIGNATURES+4($a0)
    lw      $s4,SLR_MARKER($a0)
    lw      $gp,SLR_AGE($a0)
    lw      $fp,SLR_TRAIN($a0)
    move    $s3,$zero
    move    $s5,$zero
    move    $s6,$zero
    move    $s7,$zero
.Lgso_guard:
    lw      $v0,0($s0)
    or      $v0,$v0,$zero
    si_count_taps $t4,$t5,$t6
    andi    $t0,$s6,DLH_GUARDS-1
    sll     $t0,$t0,4
    addu    $t0,$t0,$a0
    sw      $t4,GSO_HISTORY($t0)
    sw      $t5,GSO_HISTORY+4($t0)
    sw      $t6,GSO_HISTORY+8($t0)
    sw      $v0,GSO_HISTORY+12($t0)
    bne     $v0,$s4,.Lgso_bad_data
     subu   $t0,$t4,$s3
    move    $s3,$t4
    beqz    $s6,.Lgso_next
     addiu  $t0,$t0,-(31*DLH_PERIOD/2-2)
    si_pxs_accumulate $t0,$t1,$s5,.Lgso_match,.Lgso_off_grid
.Lgso_match:
    addiu   $s7,$s7,1
    sltiu   $t0,$s7,DLH_GUARDS-1
    bnez    $t0,.Lgso_next
     sll    $t1,$s5,4
    srl     $t1,$t1,4
    beq     $t1,$a2,.Lgso_found
     nop
    beq     $t1,$a3,.Lgso_found
     nop
.Lgso_next:
    addiu   $s6,$s6,1
    sltiu   $t0,$s6,DLH_LIMIT
    bnez    $t0,.Lgso_guard
     nop
    addiu   $s6,$s6,-1
    b       .Lgso_error
     li     $v0,DLH_NO_HISTORY
.Lgso_bad_data:
    b       .Lgso_error
     li     $v0,DLH_PAYLOAD_ERROR
.Lgso_off_grid:
    /* Begin a new suffix inside the same bounded observation train.
       A gap cannot contribute to a qualified 32-close ring. */
    move    $s5,$zero
    b       .Lgso_next
     move   $s7,$zero

.Lgso_found:
    sw      $s6,GSO_STEPS($a0)
    sw      $t1,GSO_SIGNATURE($a0)
    /* The matched dependent read is the last PIF access.
       Project the launch onto DPC-relative phase zero. All lane
       moves are whole 96-clock words and the fine sweep uses six. */
    move    $s4,$t5
    move    $s5,$t6
    subu    $s6,$s4,$s3
    addiu   $s6,$s6,-1
    subu    $t0,$s3,$gp
    sll     $t0,$t0,1
    addu    $t0,$t0,$s6
    addu    $t0,$t0,$fp
    li      $t1,6
    divu    $zero,$t0,$t1
    mfhi    $gp
    beqz    $gp,1f
     nop
    subu    $gp,$t1,$gp
1:  sw      $gp,SLR_STAGGER($a0)
    addu    $fp,$fp,$gp
    addu    $fp,$fp,$s6
    addiu   $t0,$fp,-GSO_BANK_LEAD
    srl     $v0,$t0,1
    addu    $v0,$v0,$s3
    bal     .Lgso_gate
     andi   $v1,$t0,1
    mfc0    $t0,$9
    lw      $t1,0($s1)
    mfc0    $t2,$9
    si_save_count GSO_BANK_PRE,$t0,$t1,$t2

    li      $a1,SLR_PIF
    lw      $a2,SLR_TAG($a0)
    li      $a3,SLR_CACHED
    addiu   $a3,$a3,gso_observe-gso_worker
    li      $t2,SUL_ENTRY
    li      $t9,SLR_CACHED
    lw      $k1,SLR_OLD($a0)
    addu    $k1,$k1,$gp
    addiu   $t0,$fp,-4
    srl     $v0,$t0,1
    addu    $v0,$v0,$s3
    bal     .Lgso_gate
     andi   $v1,$t0,1
    jalr    $t9
     nop

    mfc0    $s0,$9
    lw      $s2,0($s1)
    mfc0    $s1,$9
    si_save_count GSO_BANK_POST,$s0,$s2,$s1
    si_save_count SLR_REFERENCE,$s3,$s4,$s5
    sw      $t0,SLR_OFFER($a0)
    sw      $t5,SLR_REPLY_OPEN($a0)
    sw      $t6,SLR_REPLY_CLOSE($a0)
    sw      $v0,SLR_VALUE($a0)
    sul_tags SUL_TAG_AFTER
    b       .Lgso_return
     move   $v0,$zero
.Lgso_gate:
    si_gate_count .Lgso_late
.Lgso_late:
    b       .Lgso_return
     li     $v0,DLH_LATE_GATE
.Lgso_error:
    sw      $s6,GSO_STEPS($a0)
    sw      $s5,GSO_SIGNATURE($a0)
.Lgso_return:
    lw      $t0,88($sp)
    lw      $t1,92($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $fp,80($sp)
    ld      $gp,72($sp)
    ld      $s7,64($sp)
    ld      $s6,56($sp)
    ld      $s5,48($sp)
    ld      $s4,40($sp)
    ld      $s3,32($sp)
    ld      $s2,24($sp)
    ld      $s1,16($sp)
    ld      $s0,8($sp)
    ld      $ra,0($sp)
    jr      $ra
     daddiu $sp,$sp,96
    .balign 32
gso_caller_end:
