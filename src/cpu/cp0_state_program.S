#include "cp0_state_program.h"
#include "count_phase_gate.inc"
    .set noreorder
    .section .rodata.cp0_state_program,"a",@progbits
    .balign 32
    .globl accu_cp0_count_program,accu_cp0_count_program_end
accu_cp0_count_program:
    /* a0=private sample, a1=seed, a2=copied entry. No calls, memory
     * accesses or exits occur inside either four-read measurement. */
    .irp offset,0,32,64,96,128,160,192,224
    cache 0x14,\offset($a2)
    .endr
    sync
    mfc0 $t6,$9
    li $t7,2
    move $t8,$zero
    .balign 32
1:  nop
    mtc0 $a1,$9
    mfc0 $t0,$9
    mfc0 $t1,$9
    mfc0 $t2,$9
    mfc0 $t3,$9
    nop
    nop
    nop
    mfc0 $t5,$9
    nop
    nop
    subu $t5,$t5,$a1
    addu $t8,$t8,$t5
    addiu $t7,$t7,-1
    bnez $t7,1b
    nop
    /* Return the counter to the caller's epoch with the retained work
     * accounted for, rather than leaving it at an arbitrary test seed. */
    addu $t5,$t6,$t8
    addiu $t5,$t5,16
    mtc0 $t5,$9
    mfc0 $t4,$9
    nop
    nop
    sw $t6,0($a0)
    sw $t0,4($a0)
    sw $t1,8($a0)
    sw $t2,12($a0)
    sw $t3,16($a0)
    sw $t5,20($a0)
    sw $t4,24($a0)
    jr $ra
    nop
    .org accu_cp0_count_program+CP0_COUNT_CODE_BYTES
accu_cp0_count_program_end:

    .balign 32
    .globl accu_cp0_phase_program
accu_cp0_phase_program:
    /* a0=sample, a2=copied entry, a3=phase relative to the saved origin. */
    .set offset,0
    .rept CP0_PHASE_CODE_BYTES / 32
    cache   0x14,offset($a2)
    .set offset,offset+32
    .endr
    sync
    addiu   $t9,$a2,.Lphase_runway-accu_cp0_phase_program+20
    mfc0    $v0,$9
    accu_count_phase_jump $v0
.Lphase_runway:
    .rept 5
    nop
    .endr
    b       .Lphase_open
     nop
.Lphase_open:
    /* VR4300 User's Manual §6.3.3. Count advances every two CPU clocks.
       These read triplets distinguish the two halves without changing Count. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    .rept CP0_PHASE_SPAN - 1
    nop
    .endr
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    sw      $v0,0($a0)
    sw      $t0,4($a0)
    sw      $t1,8($a0)
    sw      $t2,12($a0)
    sw      $t3,16($a0)
    sw      $t4,20($a0)
    jr      $ra
     sw     $t5,24($a0)
    .org accu_cp0_phase_program+CP0_PHASE_CODE_BYTES
