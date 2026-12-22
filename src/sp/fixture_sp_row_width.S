#include "sp_row_width_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.126.sp_row_width,"a",@progbits
    .balign 16
    .globl accu_rws_rsp, accu_rws_rsp_end, accu_rws_issue, accu_rws_break
    .globl accu_rws_poll, accu_rws_after_pad, accu_rws_advance
accu_rws_rsp:
    lw      $s0,RWS_ADDRESS($zero)
    lw      $s1,RWS_LENGTH($zero)
    lw      $s2,RWS_COUNT($zero)
    lw      $s3,RWS_PRE_PC($zero)
    lw      $s4,RWS_POST_PC($zero)
    ori     $s5,$zero,RWS_POLLS
#ifdef RWS_DESTINATION_ARG
    lw      $s6,RWS_DESTINATION_ARG($zero)
#else
    ori     $s6,$zero,RWS_LOCAL
#endif
    move    $s7,$zero
#ifdef RWS_PROOF_LOCAL
    ori     $t3,$zero,RWS_PROOF_LOCAL
#else
    addu    $t3,$s6,$s1          /* Last word is at length field minus three. */
#endif
.Lrow:
    move    $t0,$zero
    mtc0    $s6,$0
    mtc0    $s0,$1
accu_rws_issue:
    mtc0    $s1,$2               /* The write variant selects WR_LEN here. */
    jr      $s3
     nop
    .rept RWS_PHASES-1
    nop
    .endr
accu_rws_poll:
    mfc0    $t1,$6
    bnez    $t1,accu_rws_poll
     addiu  $t0,$t0,1
    jr      $s4
     nop
    .rept RWS_PHASES-1
    nop
    .endr
accu_rws_after_pad:
    sw      $t0,0($s5)
#ifdef RWS_PROOF_LOCAL
    /* The local scalar accesses stay in DMEM for both destination banks. */
    lw      $t1,0($t3)
    lw      $t2,4($t3)
#else
    lw      $t1,0($s6)
    lw      $t2,-3($t3)
#endif
    addu    $s7,$s7,$t1
    addu    $s7,$s7,$t2
accu_rws_advance:
    addiu   $s0,$s0,RWS_STRIDE
    addiu   $s5,$s5,4
    addiu   $s2,$s2,-1
    bnez    $s2,.Lrow
     nop
    lw      $t0,RWS_COUNT($zero)
    sw      $t0,RWS_DONE($zero)
    sw      $s7,RWS_SUM($zero)
accu_rws_break:
    break   0
     nop
accu_rws_rsp_end:
    .set pop
