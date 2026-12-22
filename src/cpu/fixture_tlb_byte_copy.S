    .set noreorder
    .text
    .balign 32
    .globl timed_copy
    .ent timed_copy
timed_copy:
    /* a0 source, a1 destination, a2 length, a3 uncached timing record. */
    la      $t4,.Lwarm
    cache   0x14,0($t4)
    cache   0x14,32($t4)
    cache   0x14,64($t4)
    cache   0x14,96($t4)
    lw      $t3,0($a3)
    .balign 32
.Lwarm:
1:
    mfc0    $t0,$9
    subu    $t0,$t0,$t3
    bltz    $t0,1b
     nop
    mfc0    $t0,$9
2:
    lbu     $t7,0($a0)
    addiu   $a0,$a0,1
    addiu   $a1,$a1,1
    sb      $t7,-1($a1)
    addiu   $a2,$a2,-1
    bnez    $a2,2b
     nop
    mfc0    $t1,$9
    sync
    mfc0    $t2,$9
    sw      $t0,4($a3)
    sw      $t1,8($a3)
    sw      $t2,12($a3)
    sw      $a0,16($a3)
    sw      $a1,20($a3)
    sw      $a2,24($a3)
    jr      $ra
     sw     $t7,28($a3)
    .end timed_copy

    /* Put observer spills in indices 0x1800..0x1fff. The copy and its
       victim ranges use only indices below 0x1800. */
    .globl accu_tlb_byte_copy_sweep
    .ent accu_tlb_byte_copy_sweep
accu_tlb_byte_copy_sweep:
    addiu   $sp,$sp,-16
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    move    $s0,$sp
    la      $sp,accu_scratch + 0x7fff0
    jal     accu_tlb_byte_copy_cases
     nop
    move    $sp,$s0
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    jr      $ra
     addiu  $sp,$sp,16
    .end accu_tlb_byte_copy_sweep
