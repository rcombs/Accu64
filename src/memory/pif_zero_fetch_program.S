#include "pif_zero_fetch_layout.h"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.181.pif_zero_fetch,"a",@progbits
    .balign 32
    .globl pzf_image,pzf_end,pzf_control,pzf_first_lw,pzf_second_lw,pzf_opcodes,pzf_stub

#include "pif_zero_fetch_sampler.inc"

pzf_image:
    /* a0: trace, a1: uncached suffix or cached control, a2: last ROM
       word for the LW controls, a3: two-clock delay iterations. */
    pzf_begin pzf_end-pzf_image,.Lrestore
    beqz    $s6,.Lgap
     nop
    nop
.Lgap:
    bnez    $a3,.Lgap
     addiu  $a3,$a3,-1
    nop
    pzf_taps $t7,$t8,$t9
    jalr    $a1
     nop
    pzf_taps $a1,$a2,$at

    pzf_save PZF_ANCHOR_OPEN,$t0,$t1,$t2
    pzf_save PZF_ANCHOR_CLOSE,$t4,$t5,$t6
    pzf_save PZF_OPEN,$t7,$t8,$t9
    pzf_save PZF_CLOSE,$a1,$a2,$at
    sw      $t3,PZF_ANCHOR_VALUE($a0)
    sw      $v0,PZF_WITNESS($a0)
    sw      $v1,PZF_WITNESS+4($a0)
    lw      $t0,24($s3)
    lw      $t1,8($s4)
    mfc0    $t2,$9
    sw      $t0,PZF_POST_STATUS($a0)
    sw      $t1,PZF_POST_MI($a0)
    sw      $t2,PZF_POST_COUNT($a0)
.Lrestore:
    sw      $s0,PZF_PRE_STATUS($a0)
    sw      $s1,PZF_PRE_MI($a0)
    sw      $s2,PZF_QUIET_START($a0)
    sw      $s7,PZF_BANK($a0)
    sw      $fp,PZF_BANK+4($a0)
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    ld      $fp,72($sp)
    jr      $ra
     daddiu $sp,$sp,80

    .balign 32
pzf_control:
pzf_first_lw:
    or      $v0,$zero,$zero
    or      $v0,$v0,$zero
pzf_second_lw:
    or      $v1,$zero,$zero
    or      $v1,$v1,$v0
    jr      $ra
     ori    $v0,$v0,PZF_TAG
    .balign 32
pzf_end:
pzf_opcodes:
    lw      $v0,0($a2)
    lw      $v1,0($a2)
pzf_stub:
    jr      $ra
     ori    $v0,$zero,PZF_TAG
#include "pif_zero_timer_runner.inc"
#include "pif_return_stamp_runner.inc"
    .set pop
