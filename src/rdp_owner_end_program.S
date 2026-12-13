    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.3.rdp_owner_end_program,"a",@progbits
    .balign 32
    .globl accu_owner_end_sample, accu_owner_end_write, accu_owner_end_program_end
accu_owner_end_sample:
    /* a0 = output. Keep the complete bracket in registers. */
    lui     $t8,0xa430
    lui     $t9,0xa410
    mfc0    $t0,$9
    lw      $t1,8($t8)
    lw      $t2,0($t9)
    lw      $t3,4($t9)
    lw      $t4,8($t9)
    lw      $t5,12($t9)
    lw      $t6,8($t8)
    mfc0    $t7,$9
    sw      $t0,0($a0)
    sw      $t7,4($a0)
    sw      $t1,8($a0)
    sw      $t2,12($a0)
    sw      $t3,16($a0)
    sw      $t4,20($a0)
    sw      $t5,24($a0)
    jr      $ra
     sw     $t6,28($a0)

    .balign 32
accu_owner_end_write:
    /* a0 = output, a1 = register, a2 = value, a3 = optional START. */
    lui     $t8,0xa430
    lui     $t9,0xa410
    mfc0    $t0,$9
    lw      $t1,8($t8)
    beqz    $a3,1f
     nop
    sw      $a3,0($t9)
1:  sw      $a2,0($a1)
    sync
    lw      $t2,8($t8)
    mfc0    $t3,$9
    sw      $t0,0($a0)
    sw      $t3,4($a0)
    sw      $t1,8($a0)
    jr      $ra
     sw     $t2,12($a0)

    .balign 32
accu_owner_end_program_end:
