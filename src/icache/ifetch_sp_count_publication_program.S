#include "ifetch_count_reset_layout.h"
#include "ifetch_sp_count_publication_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.ifetch_sp_count_publication,"a",@progbits
    .balign 16
    .globl scp_tail, scp_taps, scp_ops
scp_tail:
    /* Appended to the fixed SAC1 image after MFC0 a2,Count.
       C installs the branch in one of two otherwise empty slots. */
    addiu   $t1,$t1,4
    addiu   $t6,$t6,-1
    nop
    addiu   $t2,$t2,4
    nop
    nop
    .org scp_tail+SCP_COPY_OFF-SCP_SUCCESSOR_OFF
    or      $a0,$t1,$zero        /* Eventual readback of the independent ADDIU. */
    mfc0    $a3,$9
    sync
    nop
    nop
    nop
    mfc0    $v0,$9
    jr      $ra
     nop
    .org scp_tail+SCR_BODY_BYTES-SCP_SUCCESSOR_OFF
scp_taps:
    sw      $a0,SCR_SEED($s0)    /* Immediate consumer result, saved after close. */
    sw      $a2,SCR_EARLY($s0)   /* Eventual value of the MFC0 destination. */
scp_ops:
    or      $a0,$a2,$zero
    or      $a0,$t0,$zero
    or      $t9,$s6,$zero
    .set pop
