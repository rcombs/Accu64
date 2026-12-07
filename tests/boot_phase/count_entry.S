    .set noreorder
    .section .text.boot_count_entry,"ax",@progbits
    .globl boot_count_entry
    .ent boot_count_entry
boot_count_entry:
    mfc0  $t0,$9
    lui   $t1,%hi(boot_count_elf + 0x20000000)
    addiu $t1,$t1,%lo(boot_count_elf + 0x20000000)
    sw    $t0,0($t1)
    mfc0  $t2,$11
    mfc0  $t3,$13
    mfc0  $t4,$12
    lui   $t0,0xa440
    sw    $t2,8($t1)
    sw    $t3,12($t1)
    sw    $t4,16($t1)
    lw    $t2,0($t0)
    sw    $t2,20($t1)
    lw    $t2,16($t0)
    sw    $t2,24($t1)
    lw    $t2,12($t0)
    sw    $t2,28($t1)
    lw    $t2,24($t0)
    sw    $t2,32($t1)
    lw    $t2,28($t0)
    sw    $t2,36($t1)
    lui   $t0,0xa430
    lw    $t2,8($t0)
    sw    $t2,40($t1)
    lw    $t2,12($t0)
    sw    $t2,44($t1)
    lui   $t0,0xa460
    lw    $t2,16($t0)
    sw    $t2,48($t1)
    mfc0  $t0,$9
    nop
    nop
    sw    $t0,4($t1)
    j     _start
     sync
    .end boot_count_entry

    .section .data.boot_count_elf,"aw",@progbits
    .balign 16
    .globl boot_count_elf
boot_count_elf:
    .space 52

    .section .text.boot_count_work,"ax",@progbits
    .balign 32
    .globl boot_count_work
    .ent boot_count_work
boot_count_work:
    ori   $v0,$zero,0x2468
    ori   $t0,$zero,0
    ori   $t1,$zero,0x1357
    nop
    nop
    nop
    nop
    nop
    # Eight issue slots in this loop. All three accumulators feed the result.
1:  addu  $v0,$v0,$a1
    xor   $t0,$t0,$v0
    addu  $t1,$t1,$a2
    sll   $t2,$t1,3
    xor   $t0,$t0,$t2
    addiu $a0,$a0,-1
    bne   $a0,$zero,1b
     addiu $a1,$a1,0x17
    jr    $ra
     xor  $v0,$v0,$t0
    .end boot_count_work
