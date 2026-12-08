    .set noreorder
    .set noat
    .text
    .balign 32
    .globl admission_observer, admission_observer_end
    .ent admission_observer

    /* Match the supplied fixed-admission probe. Take each closing Count
       after a dependent instruction has consumed the corresponding LW. */
admission_observer:
    lw      $t0,0($a0)
    lw      $t1,4($a0)
    lw      $t2,8($a0)
    lw      $t3,12($a0)
#ifdef ACCU64_ADMISSION_HISTORY
    lw      $a1,40($a0)
    lw      $a2,44($a0)
#endif
1:
    mfc0    $t4,$9
    subu    $t5,$t4,$t2
    bltz    $t5,1b
     nop
    mfc0    $t5,$9
    lw      $v0,0($t0)
    or      $v0,$v0,$zero
    mfc0    $t6,$9
#ifdef ACCU64_ADMISSION_HISTORY
3:
    mfc0    $t4,$9
    subu    $t7,$t4,$a2
    bltz    $t7,3b
     nop
    mfc0    $a2,$9
    lw      $a1,0($a1)
    or      $a1,$a1,$zero
    mfc0    $a3,$9
#endif
2:
    mfc0    $t4,$9
    subu    $t7,$t4,$t3
    bltz    $t7,2b
     nop
    mfc0    $t7,$9
    lw      $v1,0($t1)
    or      $v1,$v1,$zero
    mfc0    $t8,$9
    sw      $t5,16($a0)
    sw      $t6,20($a0)
    sw      $t7,24($a0)
    sw      $t8,28($a0)
    sw      $v0,32($a0)
#ifdef ACCU64_ADMISSION_HISTORY
    sw      $a2,48($a0)
    sw      $a3,52($a0)
    sw      $a1,56($a0)
#endif
    jr      $ra
     sw     $v1,36($a0)
admission_observer_end:
    .end admission_observer
