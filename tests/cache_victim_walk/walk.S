    .set noreorder
    .set noat
    .text
    .balign 32
    .globl walk_victims
    .ent walk_victims
walk_victims:
    addiu   $sp, $sp, -32
    sw      $s0, 0($sp)
    sw      $s1, 4($sp)
    sw      $s2, 8($sp)
    sw      $s3, 12($sp)
    sw      $s4, 16($sp)
    sw      $s5, 20($sp)
    sw      $s7, 28($sp)

    lw      $s0, 0($a0)
    lw      $s1, 4($a0)
    lw      $s2, 8($a0)
    lw      $s3, 12($a0)
    lw      $s4, 16($a0)
    lw      $s5, 20($a0)

    /* Prime both walkers for every logical state and both scratch lines. */
    addiu   $v0, $a0, 24
    addiu   $v1, $a0, 64
1:
    lw      $t0, 0($v0)
    lw      $t1, 0($t0)
    addiu   $v0, $v0, 4
    bne     $v0, $v1, 1b
     nop

    lw      $t0, 0($s0)
    addiu   $t6, $zero, 512
    move    $s7, $zero
    mfc0    $t7, $9
2:
    and     $t2, $s0, $s2
    and     $t3, $s0, $s4
    addu    $t2, $t2, $s3
    addu    $t3, $t3, $s5
    sw      $t6, 8($t2)
    lw      $t1, 0($t0)          /* First walker line. */
    lw      $s0, 0($t1)          /* Second walker line, supplies the next primary. */
    lw      $t5, 4($t1)          /* Checksum payload on the resident second line. */
    sw      $t6, 8($t3)
    lw      $t0, 0($s0)          /* Next primary, possibly evicts the stored line. */
    addu    $s7, $s7, $t5
    addiu   $t6, $t6, -1
    bne     $t6, $zero, 2b
     nop
    mfc0    $t8, $9

    /* Witness eviction through KSEG1 before the caller or cache maintenance. */
    lw      $v0, 0($a0)
    lui     $v1, 0x2000
    or      $v0, $v0, $v1
    or      $s1, $s1, $v1
    lw      $t2, 8($v0)
    lw      $t3, 8($s1)
    sw      $t7, 0($a1)
    sw      $t8, 4($a1)
    sw      $s7, 8($a1)
    sw      $s0, 12($a1)
    sw      $t2, 16($a1)
    sw      $t3, 20($a1)

    lw      $s0, 0($sp)
    lw      $s1, 4($sp)
    lw      $s2, 8($sp)
    lw      $s3, 12($sp)
    lw      $s4, 16($sp)
    lw      $s5, 20($sp)
    lw      $s7, 28($sp)
    jr      $ra
     addiu  $sp, $sp, 32
    .end walk_victims
