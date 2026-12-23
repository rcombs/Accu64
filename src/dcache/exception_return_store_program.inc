    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32,0
    .globl accu_crs_runner, accu_crs_runner_end, accu_crs_trap, accu_crs_resume
    .globl accu_crs_handler, accu_crs_handler_end, accu_crs_preinstall, accu_crs_epc
    .globl accu_crs_status_arg, accu_crs_status, accu_crs_restore, accu_crs_start_store
    .globl accu_crs_pre_return, accu_crs_end_store, accu_crs_return

accu_crs_runner:
    addiu   $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    move    $s7,$sp
    li      $sp,CLR_FRAME
    li      $s0,CLR_LIVE
    li      $s1,CLR_RUNNER
    addiu   $s1,$s1,accu_crs_trap-accu_crs_runner
    addiu   $s2,$s1,accu_crs_resume-accu_crs_trap

    warm    CLR_HANDLER, (accu_crs_handler_end-accu_crs_handler), 32, 1
    warm    CLR_RUNNER, (accu_crs_runner_end-accu_crs_runner), 32, 1
    warm    0x80000180, 32, 32, 1
    warm    CLR_LIVE, CRS_LIVE_BYTES, 16
    warm    CLR_FRAME, CLR_FRAME_BYTES, 16
    context seed CLR_ORIGINAL
accu_crs_trap:
    syscall
    nop
    .balign 32,0
accu_crs_resume:
    mfc0    $k1,$9
    nop
    nop
    mfc0    $s3,$9
    nop
    nop
    mfc0    $k0,$9
    sw      $s4,0($s0)
    sw      $s5,4($s0)
    sw      $s6,8($s0)
    sw      $k1,12($s0)
    sw      $s3,16($s0)
    sw      $k0,20($s0)
    sw      $k1,CLR_RESUME($s0)
    sw      $s1,CRS_PRE_RETURN($s0)
    mfc0    $k1,$12
    sw      $k1,CLR_EXIT_SR($s0)
    mfc0    $k0,$14
    sw      $k0,CLR_RETURN_EPC($s0)
    andi    $k0,$k1,2
    beqz    $k0,.Lcrs_witness
     nop
    /* The JR control leaves EXL set through the closing triplet. */
    xori    $k1,$k1,2
    mtc0    $k1,$12
    nop
    nop
    nop
.Lcrs_witness:
    li      $sp,CLR_WITNESS
    context sd
    move    $sp,$s7
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32,0
accu_crs_runner_end:

accu_crs_handler:
    mfc0    $k0,$13
    andi    $k0,$k0,0x7c
    xori    $k0,$k0,0x20
    bnez    $k0,.Lcrs_fault
     nop
    mfc0    $k0,$14
    bne     $k0,$s1,.Lcrs_fault
     nop
    sw      $k1,CLR_ENTRY($s0)
    context sd
    mfc0    $k1,$9
    sw      $k1,CLR_SAVED($s0)
    mfc0    $k0,$13
    sw      $k0,CLR_CAUSE($s0)
    mfc0    $k0,$14
    sw      $k0,CLR_EPC($s0)
    mfc0    $s3,$12
    sw      $s3,CLR_ENTRY_SR($s0)
accu_crs_preinstall:
    nop
    lw      $t8,CRS_ORIGIN($s0)
    lw      $a3,CRS_PHASE($s0)
    li      $t9,CLR_HANDLER
    addiu   $t9,$t9,(.Lcrs_pad-accu_crs_handler)+20
    accu_count_phase_jump $t8
.Lcrs_pad:
    .space 20,0
    b       .Lcrs_open
     nop

    /* The 16 seed writes extend the shared phase gate's usual path.
       Keep all sampled Count registers live through the closing triplet. */
.Lcrs_open:
    context seed CLR_REPLACED
    mfc0    $s4,$9
    nop
    nop
    mfc0    $s5,$9
    nop
    nop
    nop
    nop
    mfc0    $s6,$9
accu_crs_start_store:
    sw      $s6,CLR_TAIL($s0)
accu_crs_epc:
    mtc0    $s2,$14
accu_crs_status_arg:
    move    $k0,$s3
accu_crs_status:
    nop
accu_crs_restore:
    /* VR4300 User's Manual Table 19-2 requires two intervening
       instructions after writing EPC and three after writing Status. */
    .space  CLR_REGS * 4
accu_crs_pre_return:
    mfc0    $s1,$9
accu_crs_end_store:
    sw      $s1,CLR_ERET($s0)
accu_crs_return:
    eret
    nop
.Lcrs_fault:
    j       inthandler
     nop
    .balign 32,0
accu_crs_handler_end:
    .set pop
