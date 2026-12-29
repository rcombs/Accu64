/* Runs wholly in SP IMEM, before calibrated RDRAM or a warmed RDRAM
   caller exists. Timed Compare and NOP use the existing c00 image. */
    .section .rodata.accu_boot_divider,"a",@progbits
    .balign 32
    .globl cch_runner, cch_runner_end, cch_witness, cch_witness_end
cch_runner:
    move    $t7,$ra
    move    $t6,$a0
    move    $t4,$a3
1:  mfc0    $t0,$9
    subu    $t0,$t0,$a1
    bltz    $t0,1b
     nop
    mfc0    $t5,$9
    jalr    $a2
     addiu  $a0,$a0,4
    beqz    $t4,2f
     sw     $t5,0($t6)
    sw      $v1,4($t6)
    sw      $t9,8($t6)
    sw      $a2,12($t6)
    sw      $a3,16($t6)
    sw      $v0,20($t6)
    sw      $a1,24($t6)
2:  jr      $t7
     nop
cch_runner_end:
    .org cch_runner + ACCU_IPL3_DIVIDER_RESET - CCH_RUNNER
    spa_register_body cch_witness
cch_witness_end:
    .org cch_witness + CCH_RUNNER - CCH_WITNESS
