    .set noreorder
    .set nomacro

    # This CPU kernel runs from halted SP IMEM. Keep results in GPRs until
    # the selector and INIT are clear again. All bus accesses before then
    # target MI_INIT_MODE. a0 is the command, a1 is the prearm and a2 is DMEM.
    .section .rodata.mi_init_probe,"a",@progbits
    .balign 32
    .globl mi_init_probe, mi_init_probe_end
mi_init_probe:
    lui   $t0,0xa430
    ori   $t1,$zero,0x008f
    sw    $t1,0($t0)
    sync
    lw    $t2,0($t0)         # Primed mode.
    sw    $a1,0($t0)
    sync
    lw    $t3,0($t0)         # Prearmed mode.
    mfc0  $t4,$9
    nop
    nop
    sw    $a0,0($t0)
    sync
    lw    $t5,0($t0)         # The only tested command this visit.
    mfc0  $t6,$9
    ori   $t1,$zero,0x108f
    sw    $t1,0($t0)
    sync
    lw    $t7,0($t0)
    andi  $v0,$t7,0x280
    beq   $v0,$zero,2f
     or   $v1,$t7,$zero
    sw    $t1,0($t0)        # Retry restoration before returning to RDRAM.
    sync
    lw    $v1,0($t0)
    andi  $v0,$v1,0x280
1:  bne   $v0,$zero,1b      # Remain parked if the hardware cannot close the gate.
     nop
2:  sw    $t2,0($a2)
    sw    $t3,4($a2)
    sw    $t4,8($a2)
    sw    $t5,12($a2)
    sw    $t6,16($a2)
    sw    $t7,20($a2)
    sw    $v1,24($a2)
    jr    $ra
     sync
mi_init_probe_end:
