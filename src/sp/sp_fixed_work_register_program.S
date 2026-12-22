#include "sp_row_observer_layout.h"
#include "sp_fixed_work_register_layout.h"

    .section .rodata.sp_fixed_work_register,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 16
    .globl accu_fwr_rsp, accu_fwr_offer, accu_fwr_first, accu_fwr_read, accu_fwr_repeat, accu_fwr_rsp_end
    .globl accu_fwr_sham, accu_fwr_addr
accu_fwr_rsp:
    lw      $t0,SOC_IN_DRAM($zero)
    lw      $t1,SOC_IN_LOCAL($zero)
    lw      $t2,SOC_IN_LENGTH($zero)
    ori     $t3,$zero,FWR_ITERATIONS
    move    $t4,$zero
    addiu   $t6,$zero,-1
    mtc0    $t1,$0
    mtc0    $t0,$1
accu_fwr_offer:
    mtc0    $t2,$2
accu_fwr_first:
    b       accu_fwr_read
     nop
    /* Both loop targets use the same sled and read PC. The first
       branch chooses the initial delay. The returning branch chooses
       two or three slots, independently of the initial delay. */
    .rept FWR_PHASES-1
    nop
    .endr
accu_fwr_read:
    /* SGI RSP Programmer's Guide, Table 4-1. Use only read-only
       interfaces in the loop. The dependent branch has a common
       outcome for BUSY, DRAM_ADDR, and the scalar control. */
    mfc0    $t5,$6
    beq     $t5,$t6,.Lbad
     addiu  $t4,$t4,1
    addiu   $t3,$t3,-1
accu_fwr_repeat:
    bnez    $t3,accu_fwr_read
     nop
    b       .Lsave
     ori    $t7,$zero,SOC_DONE
.Lbad:
    move    $t7,$zero
.Lsave:
    /* All arms take this one common BUSY witness after fixed work and
       before BREAK. The CPU checks BUSY again after observing IP2. */
    mfc0    $t0,$6
    sw      $t0,FWR_OUT_BUSY($zero)
    sw      $t5,FWR_OUT_VALUE($zero)
    sw      $t4,SOC_OUT_POLLS($zero)
    sw      $t7,SOC_OUT_DONE($zero)
    break   0
     nop
accu_fwr_rsp_end:

accu_fwr_sham:
    or      $t5,$zero,$zero
accu_fwr_addr:
    mfc0    $t5,$1
    .set pop
