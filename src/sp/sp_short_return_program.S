#include "sp_short_return_layout.h"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.sp_short_return,"a",@progbits
    .balign 32
    .globl ssrt_image,ssrt_end,ssrt_prefix,ssrt_stub,ssrt_slot,ssrt_close

#include "memory/pif_zero_fetch_sampler.inc"

ssrt_image:
    /* Use PZF1's warmed caller and dependent PIF anchor. a2 supplies
       either the expected tag or zero. One existing opening padding
       slot copies it to the output register in both treatments. */
    /* An inherited SI DMA error is sticky status. The guest compares
       the entire status before and after this read-only call. */
    pzf_begin ssrt_end-ssrt_image,.Lrestore,reject=SSRT_SI_ACTIVE
    beqz    $s6,.Lgap
     nop
    nop
.Lgap:
    bnez    $a3,.Lgap
     addiu  $a3,$a3,-1
    or      $v0,$a2,$zero
    pzf_taps $t7,$t8,$t9
    jalr    $a1
     nop
ssrt_close:
    pzf_taps $a1,$a2,$at

    pzf_save PZF_ANCHOR_OPEN,$t0,$t1,$t2
    pzf_save PZF_ANCHOR_CLOSE,$t4,$t5,$t6
    pzf_save PZF_OPEN,$t7,$t8,$t9
    pzf_save PZF_CLOSE,$a1,$a2,$at
    sw      $t3,PZF_ANCHOR_VALUE($a0)
    sw      $v0,PZF_WITNESS($a0)
    sw      $v1,PZF_WITNESS+4($a0)
    sw      $ra,SSRT_LINK($a0)
    mfc0    $t4,$12
    lw      $t0,24($s3)
    lw      $t1,8($s4)
    mfc0    $t2,$9
    sw      $t4,SSRT_CPU_STATUS($a0)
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

    /* Both entry PCs are line-aligned and the terminating JR stays at
       the same address for both lengths. Our captured link distinguishes
       the fixed cached landing from an early or missing return. */
    .org ssrt_image+SSRT_CACHED
ssrt_prefix:
    .rept SSRT_PREFIX
    addiu   $v1,$v1,1
    .endr
ssrt_stub:
    jr      $ra
ssrt_slot:
     ori    $v0,$zero,PZF_TAG
    .balign 32
ssrt_end:
    .set pop
