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
    /* The dense BTF1 scan also dispatches from IMEM. Cycling back
       through cartridge code between visits moves the later startup
       apertures by the time spent fetching the scan itself. */
    .globl btf_runner, btf_runner_end
    .balign 8
btf_runner:
    addiu   $sp,$sp,-40
    sw      $ra,0($sp)
    sw      $s0,4($sp)
    sw      $s1,8($sp)
    sw      $s2,12($sp)
    sw      $s3,16($sp)
    sw      $s4,20($sp)
    sw      $s5,24($sp)
    sw      $s6,28($sp)
    sw      $s7,32($sp)
    move    $s0,$a0
    move    $s4,$a1
    move    $s2,$zero
    move    $s3,$zero
    move    $s6,$zero
    lui     $s5,CCH_WORK>>16
    ori     $s5,$s5,CCH_WORK&0xffff
    mfc0    $s1,$9
    addiu   $s1,$s1,2*BHE_PERIOD
    sw      $s1,BTF_COLD_CENTER($s0)
.Lbtf_shot:
    sltiu   $t0,$s2,BTF_COARSE
    beqz    $t0,.Lbtf_refine
     move   $t1,$s2
    beqz    $s4,1f
     addiu  $t0,$zero,BTF_COARSE-1
    subu    $t1,$t0,$t1
1:  sll     $t0,$t1,5
    sll     $t1,$t1,3
    b       .Lbtf_call
     addu   $t0,$t0,$t1                 /* Coarse offsets 0, 40, ..., 1960 Count. */
.Lbtf_refine:
    sltiu   $t0,$s2,BTF_COARSE+BTF_FINE
    beqz    $t0,.Lbtf_quiet
     addiu  $t1,$s2,-BTF_COARSE
    beqz    $s4,1f
     addiu  $t0,$zero,BTF_COARSE+BTF_FINE-1
    subu    $t1,$t0,$s2
1:  sll     $t0,$t1,1
    addu    $t0,$t0,$t1
    addiu   $t0,$t0,-43
    b       .Lbtf_call
     addu   $t0,$t0,$s3
.Lbtf_quiet:
    sltiu   $t1,$s2,BTF_COARSE+BTF_FINE+1
    xor     $t1,$t1,$s4
    beqz    $t1,1f
     addiu  $t0,$s3,500
    addiu   $t0,$s3,-500
1:
.Lbtf_call:
    addu    $s7,$s1,$t0
    move    $a0,$s5
    move    $a1,$s7
    lui     $a2,CCH_WITNESS>>16
    ori     $a2,$a2,CCH_WITNESS&0xffff
    bal     cch_runner
     ori    $a3,$zero,1

    /* Same reversible gap encoding as CCH1. Each visit checks the
       actual launch bracket, all four gap fields and the IMEM tag. */
    lw      $t0,0($s5)
    subu    $t5,$t0,$s7
    sltiu   $t4,$t5,256
    beqz    $t4,.Lbtf_bad
     lw     $t1,4($s5)
    subu    $t2,$t1,$t0
    sltiu   $t4,$t2,128
    beqz    $t4,.Lbtf_bad
     sll    $t2,$t2,8
    or      $t5,$t5,$t2
    move    $t0,$t1
    .macro btf_gap offset, base, shift
    lw      $t2,\offset($s5)
    subu    $t3,$t2,$t0
    addiu   $t3,$t3,-\base
    sltiu   $t4,$t3,16
    beqz    $t4,.Lbtf_bad
     move   $t0,$t2
    sll     $t3,$t3,\shift
    or      $t5,$t5,$t3
    .endm
    btf_gap 8,116,16
    btf_gap 12,116,20
    btf_gap 16,176,24
    btf_gap 20,146,28
    lw      $t2,24($s5)
    ori     $t3,$zero,BHE_TAG
    bne     $t2,$t3,.Lbtf_bad
     sll    $t0,$s2,2
    addu    $t0,$t0,$s0
    sw      $t5,BTF_COLD_ROWS($t0)

    /* Recenter the fine scan on the midpoint of the first interval
       that actually stretched. Project it into the witness's inner
       aperture using the same visit's actual launch-to-inner cost. */
    bnez    $s6,.Lbtf_next
     sltiu  $t0,$s2,BTF_COARSE
    beqz    $t0,.Lbtf_next
     lw     $a2,4($s5)
    .macro btf_find offset, quiet
    move    $a3,$a2
    lw      $a2,\offset($s5)
    subu    $t0,$a2,$a3
    sltiu   $t1,$t0,\quiet+1
    beqz    $t1,.Lbtf_aim
     srl    $t0,$t0,1
    .endm
    btf_find 8,120
    btf_find 12,120
    btf_find 16,180
    btf_find 20,150
    b       .Lbtf_next
     nop
.Lbtf_aim:
    addu    $t0,$t0,$a3
    lw      $t1,8($s5)
    subu    $t0,$t0,$t1
    subu    $t1,$s7,$s1
    addu    $t0,$t0,$t1
    addiu   $s3,$t0,-60
    sw      $s3,BTF_COLD_AIM($s0)
    ori     $s6,$zero,1
.Lbtf_next:
    addiu   $s2,$s2,1
    sltiu   $t0,$s2,BTF_COLD_COUNT
    bnez    $t0,.Lbtf_shot
     addiu  $s1,$s1,BTF_STRIDE*BHE_PERIOD
    b       .Lbtf_end
     nop
.Lbtf_bad:
    ori     $t0,$zero,2
    sw      $t0,BTF_COLD_FLAGS($s0)
    addiu   $t1,$s0,BTF_COLD_ROWS+4*(BTF_COLD_COUNT-7)
    addiu   $t2,$s5,28
1:  lw      $t0,0($s5)
    sw      $t0,0($t1)
    addiu   $s5,$s5,4
    bne     $s5,$t2,1b
     addiu  $t1,$t1,4
.Lbtf_end:
    sw      $s2,BTF_COLD_DONE($s0)
    lw      $ra,0($sp)
    lw      $s0,4($sp)
    lw      $s1,8($sp)
    lw      $s2,12($sp)
    lw      $s3,16($sp)
    lw      $s4,20($sp)
    lw      $s5,24($sp)
    lw      $s6,28($sp)
    lw      $s7,32($sp)
    jr      $ra
     addiu  $sp,$sp,40
btf_runner_end:
    .org cch_runner + ACCU_IPL3_DIVIDER_RESET - CCH_RUNNER
    spa_register_body cch_witness
cch_witness_end:
    .org cch_witness + CCH_RUNNER - CCH_WITNESS
