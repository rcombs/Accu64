    .section .text.accu_auto_wait,"ax",@progbits
    .balign 4
    .globl boot_auto_boundary_wait
boot_auto_boundary_wait:
    /* The original wait(0x100) loop and return, in Stage 1 DMEM. */
    addiu   $v0,$zero,0x100
1:  addiu   $v0,$v0,-1
    bnez    $v0,1b
     nop
    jr      $ra
     nop

    .section .accu_auto_boundary,"ax",@progbits
    .balign 4
    .globl boot_auto_boundary_trip
boot_auto_boundary_trip:
    /* a0: chip ID, a1: original MODE command, a2: MODE address,
       a3: DMEM output with the original gated read helper at word 7. */
    addiu   $sp,$sp,-56
    sw      $ra,16($sp)
    sw      $s0,20($sp)
    sw      $s1,24($sp)
    sw      $s2,28($sp)
    sw      $s3,32($sp)
    sw      $s4,36($sp)
    sw      $s5,40($sp)
    sw      $s6,44($sp)
    sw      $s7,48($sp)
    sw      $a3,52($sp)
    move    $s0,$a0
    lw      $s1,28($a3)
    move    $s5,$zero

    /* Count advances at half the CPU rate (VR4300 UM §6.3.3).
       Only the NOP word selected before boot is replaced. The posted
       command, wait, two gated calls and register consumers stay put. */
    mfc0    $s2,$9
.Lauto_store_m2:
    nop
.Lauto_store_m1:
    nop
    sw      $a1,0($a2)
.Lauto_store_p1:
    nop
.Lauto_store_p2:
    nop
    mfc0    $s3,$9
    bal     boot_auto_boundary_wait
.Lauto_wait_delay:
     nop
    mfc0    $s4,$9
.Lauto_wait_return:
    nop
    addiu   $a1,$zero,3
    jalr    $s1
     move   $a0,$s0
.Lauto_read1_return:
    nop
    move    $s6,$v0
.Lauto_read1_consumed:
    nop
    /* Reload the register index explicitly at the fixed second call. */
    addiu   $a1,$zero,3
    jalr    $s1
     move   $a0,$s0
.Lauto_read2_return:
    nop
.Lauto_read2_next:
    nop
.Lauto_read2_next2:
    nop
    move    $s7,$v0
.Lauto_read2_consumed:
    nop

    /* Decode the second gated read with the original six MODE bits. */
    srl     $v1,$v0,30
    srl     $a0,$v0,21
    andi    $a0,$a0,2
    andi    $v1,$v1,1
    or      $v1,$v1,$a0
    srl     $a0,$v0,12
    andi    $a0,$a0,4
    or      $v1,$v1,$a0
    srl     $a0,$v0,28
    andi    $a0,$a0,8
    or      $v1,$v1,$a0
    srl     $a0,$v0,19
    andi    $a0,$a0,16
    srl     $v0,$v0,10
    or      $v1,$v1,$a0
    andi    $v0,$v0,32
    or      $v0,$v1,$v0
    or      $v0,$v0,$zero
    mfc0    $t0,$9
    lw      $a3,52($sp)
    sw      $s2,0($a3)
    sw      $s3,4($a3)
    sw      $s4,8($a3)
    sw      $t0,12($a3)
    sw      $s5,16($a3)
    sw      $s6,20($a3)
    sw      $s7,24($a3)
    lw      $ra,16($sp)
    lw      $s0,20($sp)
    lw      $s1,24($sp)
    lw      $s2,28($sp)
    lw      $s3,32($sp)
    lw      $s4,36($sp)
    lw      $s5,40($sp)
    lw      $s6,44($sp)
    lw      $s7,48($sp)
    jr      $ra
     addiu   $sp,$sp,56

    .section .rodata.accu_auto_boundary,"a",@progbits
    .balign 4
    .globl boot_auto_boundary_sites,boot_auto_boundary_opcodes
boot_auto_boundary_sites:
    .word .Lauto_store_m2,.Lauto_store_m1,.Lauto_store_p1,.Lauto_store_p2
    .word .Lauto_wait_delay,.Lauto_wait_return,.Lauto_read1_return,.Lauto_read1_consumed
    .word .Lauto_read2_return,.Lauto_read2_next,.Lauto_read2_next2,.Lauto_read2_consumed
boot_auto_boundary_opcodes:
    mfc0    $s5,$9
    or      $s5,$zero,$zero
