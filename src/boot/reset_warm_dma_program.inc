    .balign 32
    .globl rwd_exception, rwd_visit, rwd_end

    .macro rwd_sample
    mfc0    $t5,$9
    lw      $t6,24($t2)
    mfc0    $t7,$9
    lw      $t8,8($t3)
    mfc0    $t9,$9
    .endm

    .macro rwd_store where,r0,r1,r2,r3,r4
    sw      \r0,\where($a0)
    sw      \r1,\where+4($a0)
    sw      \r2,\where+8($a0)
    sw      \r3,\where+12($a0)
    sw      \r4,\where+16($a0)
    .endm

    .macro rwd_current where
    rwd_store \where,$t5,$t6,$t7,$t8,$t9
    .endm

    .macro rwd_previous where
    rwd_store \where,$v0,$v1,$a1,$a2,$a3
    .endm

    .macro rwd_remember
    move    $v0,$t5
    move    $v1,$t6
    move    $a1,$t7
    move    $a2,$t8
    move    $a3,$t9
    .endm

    .macro rwd_require_idle
    andi    $t0,$t6,0x100b
    andi    $t1,$t8,2
    or      $t0,$t0,$t1
    bnez    $t0,.Lrwd_return
     ori    $t1,$zero,RWD_BLOCKED
    .endm

rwd_exception:
    rvd_exception_body rwd_visit

    .balign 32
rwd_visit:
    li      $t0,RVD_CODE
    addiu   $t1,$t0,RWD_CODE_BYTES
.Lrwd_warm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lrwd_warm
     nop

    lui     $t2,0xa480
    lui     $t3,0xa430
    sw      $a1,RWD_GAP($a0)
    rwd_sample
    rwd_current RWD_PRE
    rwd_require_idle
    mfc0    $t0,$9
    nop
    nop
    addu    $t0,$t0,$a1
.Lrwd_wait:
    mfc0    $t1,$9
    nop
    nop
    subu    $t1,$t1,$t0
    bltz    $t1,.Lrwd_wait
     nop

    /* Recheck after the wait, before taking ownership of SI_DRAM_ADDR. */
    rwd_sample
    rwd_current RWD_READY
    rwd_require_idle
    lw      $t0,0($t2)
    sw      $t0,RWD_DRAM_OLD($a0)
    li      $t0,(RWD_BUFFER&0x1fffffff)
    sw      $t0,0($t2)
    sync

    /* VR4300 UM §6.3.3. The write is in slot nine of the opening
       triplet. The closing Count follows a drain of the posted write.
       The standard SI read copies into private RDRAM. */
    li      $t0,0x1fc007c0
    rvd_taps $t5,$t6,$t7
    nop
    nop
    sw      $t0,4($t2)
    sync
    mfc0    $t8,$9
    sw      $t5,RWD_OFFER($a0)
    sw      $t6,RWD_OFFER+4($a0)
    sw      $t7,RWD_OFFER+8($a0)
    sw      $t8,RWD_OFFER_AFTER($a0)
    li      $t4,RWD_TIMEOUT
    addu    $t4,$t4,$t8

    /* Bracket each SI and MI read independently. Keep the preceding
       pair in registers so poll cadence does not depend on report RAM. */
    rwd_sample
    rwd_current RWD_FIRST_PAIR
    rwd_remember
.Lrwd_pending:
    andi    $t0,$t6,3
    andi    $t1,$t8,2
    beqz    $t0,.Lrwd_edge
     nop
    bnez    $t1,.Lrwd_edge
     subu   $t0,$t9,$t4
    bgez    $t0,.Lrwd_timeout
     nop
    rwd_remember
    rwd_sample
    b       .Lrwd_pending
     nop

.Lrwd_edge:
    rwd_previous RWD_LAST_PENDING
    rwd_current RWD_EDGE
.Lrwd_partial:
    andi    $t0,$t6,3
    andi    $t1,$t8,2
    xori    $t1,$t1,2
    or      $t0,$t0,$t1
    beqz    $t0,.Lrwd_complete
     subu   $t0,$t9,$t4
    bgez    $t0,.Lrwd_timeout
     nop
    rwd_remember
    rwd_sample
    b       .Lrwd_partial
     nop

.Lrwd_complete:
    rwd_previous RWD_LAST_PARTIAL
    rwd_current RWD_COMPLETE
    sw      $zero,24($t2)
    lw      $t0,RWD_DRAM_OLD($a0)
    sw      $t0,0($t2)
    sync
    lw      $t0,24($t2)
    lw      $t1,8($t3)
    lw      $t6,0($t2)
    sw      $t0,RWD_ACK_SI($a0)
    sw      $t1,RWD_ACK_MI($a0)
    sw      $t6,RWD_DRAM_RESTORED($a0)

    li      $t1,RWD_BUFFER
    lw      $t0,-4($t1)
    lw      $t2,64($t1)
    sw      $t0,RWD_GUARD_LEFT($a0)
    sw      $t2,RWD_GUARD_RIGHT($a0)
    /* Only the guards are read. Clear the private transfer area
       after the completed transfer and never include it in a report. */
    .set rwd_buffer_off,0
    .rept 8
    sd      $zero,rwd_buffer_off($t1)
    .set rwd_buffer_off,rwd_buffer_off+8
    .endr
    sync

    li      $t3,RVD_PIF_DATA
    mfc0    $t0,$9
    nop
    nop
    addiu   $t0,$t0,RVQ_NEXT
.Lrwd_ram_wait:
    mfc0    $t1,$9
    nop
    nop
    subu    $t1,$t1,$t0
    bltz    $t1,.Lrwd_ram_wait
     nop
    rvd_taps $t0,$t1,$t2
    nop
    nop
    lw      $t6,0($t3)
    or      $t6,$t6,$zero
    rvd_taps $t3,$t4,$t5
    sw      $t0,RWD_RAM_OPEN($a0)
    sw      $t1,RWD_RAM_OPEN+4($a0)
    sw      $t2,RWD_RAM_OPEN+8($a0)
    sw      $t3,RWD_RAM_CLOSE($a0)
    sw      $t4,RWD_RAM_CLOSE+4($a0)
    sw      $t5,RWD_RAM_CLOSE+8($a0)
    b       .Lrwd_return
     ori    $t1,$zero,RWD_OK

.Lrwd_timeout:
    rwd_previous RWD_LAST_PARTIAL
    rwd_current RWD_COMPLETE
    ori     $t1,$zero,RWD_TIMED_OUT
.Lrwd_return:
    sw      $t1,RWD_DONE($a0)
    sync
    jr      $ra
     nop
rwd_end:
