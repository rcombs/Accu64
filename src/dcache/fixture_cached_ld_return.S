#include "cached_ld_return_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_clr_runner, accu_clr_runner_end, accu_clr_train, accu_clr_train_done
    .globl accu_clr_trap, accu_clr_resume, accu_clr_close
    .globl accu_clr_handler, accu_clr_handler_end, accu_clr_status, accu_clr_restore

#include "vi/vi_irq_context.inc"

    .macro warm start, size, stride, code=0
    li      $t0,\start
    addiu   $t1,$t0,\size
.Lwarm\@:
    .if \code
    cache   0x14,0($t0)
    .else
    lw      $t2,0($t0)
    .endif
    addiu   $t0,$t0,\stride
    bne     $t0,$t1,.Lwarm\@
     nop
    .endm

accu_clr_runner:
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
    addiu   $s1,$s1,accu_clr_trap-accu_clr_runner
    addiu   $s2,$s1,accu_clr_resume-accu_clr_trap

    /* Prime every live line after the caller's stack and the copied code
       have been touched. No memory access follows except the experiment. */
    warm    CLR_HANDLER, (accu_clr_handler_end-accu_clr_handler), 32, 1
    warm    CLR_RUNNER, (accu_clr_runner_end-accu_clr_runner), 32, 1
    warm    0x80000180, 32, 32, 1
    warm    CLR_LIVE, CLR_LIVE_BYTES, 16
    warm    CLR_FRAME, CLR_FRAME_BYTES, 16
    bnez    $a0,.Lcontext
     nop

    /* VR4300 User's Manual §§3.2.1 and 6.3.3. Recover both half-Count
       residues with the common 3/5-clock opening and 3/3-clock close. */
    context seed CLR_ORIGINAL
    .balign 32,0
    mfc0    $s1,$9
    nop
    nop
    mfc0    $s2,$9
    nop
    nop
    nop
    nop
    mfc0    $s3,$9
accu_clr_train:
    .space  (CLR_REGS + 9) * 4
accu_clr_train_done:
    sw      $s1,0($s0)
    sw      $s2,4($s0)
    sw      $s3,8($s0)
    sw      $s4,12($s0)
    sw      $s5,16($s0)
    sw      $s6,20($s0)
    b       .Lwitness
     nop

    /* Seed the trap at the same PC and stamp the first resumed instruction. */
    .balign 32,0
.Lcontext:
    context seed CLR_ORIGINAL
accu_clr_trap:
    syscall
    nop
accu_clr_resume:
    mfc0    $k1,$9
    nop
    nop
    mfc0    $s3,$9
    nop
    nop
    mfc0    $s6,$9
    sw      $s4,0($s0)
    sw      $s5,4($s0)
    sw      $k1,12($s0)
    sw      $s3,16($s0)
    sw      $s6,20($s0)
    sw      $k1,CLR_RESUME($s0)
    mfc0    $k1,$12
    sw      $k1,CLR_EXIT_SR($s0)
    mfc0    $k1,$14
    sw      $k1,CLR_RETURN_EPC($s0)
.Lwitness:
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
accu_clr_runner_end:

/* Copy the seven timestamp instructions to the slot following the train.
   The installer supplies the branch and its NOP delay slot afterward. */
accu_clr_close:
    mfc0    $s4,$9
    nop
    nop
    mfc0    $s5,$9
    nop
    nop
    mfc0    $s6,$9

    .balign 32,0
accu_clr_handler:
    mfc0    $k0,$13
    andi    $k0,$k0,0x7c
    xori    $k0,$k0,0x20
    bnez    $k0,.Lfault
     nop
    mfc0    $k0,$14
    bne     $k0,$s1,.Lfault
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
    context seed CLR_REPLACED

    /* Recover the return half-phases around the existing tail and resume
       stamps. Keep the EPC/Status/restore sequence between them intact. */
    mfc0    $s4,$9
    nop
    nop
    mfc0    $s5,$9
    nop
    nop
    nop
    nop
    mfc0    $k1,$9
    sw      $k1,CLR_TAIL($s0)
    mtc0    $s2,$14
    move    $k0,$s3
accu_clr_status:
    nop
accu_clr_restore:
    /* VR4300 User's Manual Table 19-2 specifies two intervening
       instructions for EPC before ERET and three for Status. The
       length-matched NOP block keeps these gaps in the sham. */
    .space  CLR_REGS * 4
    mfc0    $k1,$9
    sw      $k1,CLR_ERET($s0)
    eret
    nop
.Lfault:
    j       inthandler
     nop
    .balign 32,0
accu_clr_handler_end:
    .set pop

#include "exception_return_store_program.inc"
#include "dirty_ld_context_program.inc"
#include "sysad_sync_return_program.inc"
