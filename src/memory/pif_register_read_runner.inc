#include "pif_register_read_layout.h"

    .section .rodata.accu64.after_scopes.final.186.pif_register_read,"a",@progbits
    .balign 32
    .globl prx_image,prx_end,prx_entry,prx_gate,prx_open,prx_close,prx_ops
    .globl prx_first,prx_second,prx_middle,prx_tail,prx_reg_use

    .macro prx_prepare restore
    prr_line \restore,PWS_LINE_TRIES,PWS_LINE_BRACKET
    sw      $t2,PRX_LINE($a0)
    sw      $t6,PRX_LINE+4($a0)
    lw      $t0,PRX_AGE($a0)
    addu    $t6,$t6,$t0
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t6
    bltz    $t0,1b
     nop
    lui     $t0,0xa470
    mfc0    $t1,$9
    lw      $t2,16($t0)
    sw      $t2,PRX_RI_BEFORE($a0)
    sw      $t1,PRX_RI_START($a0)
    .endm

prx_image:
    prr_setup prx_image,prx_end,.Lprx_restore,prx_prepare
.Lprx_gap:
    bnez    $a3,.Lprx_gap
     addiu  $a3,$a3,-1
prx_gate:
    b       1f
     nop
1:  nop
prx_open:
    prr_taps $t7,$t8,$t9

    /* The PIF LW PCs and their dependent uses stay fixed. In a
       truncated arm, an adjacent consumer records the last actual
       register response before the remainder runs register-only. */
prx_first:
    or      $v0,$zero,$zero
    or      $s5,$v0,$zero
prx_middle:
    .rept PRX_GAPS
    nop
    .endr
prx_second:
    or      $v1,$zero,$zero
    or      $s8,$v1,$zero
prx_tail:
    nop
    nop
prx_reg_use:
    or      $gp,$s7,$zero
prx_close:
    prr_taps $a1,$a2,$at

    lui     $s6,0xa470
    lw      $a3,16($s6)
    mfc0    $s6,$9
    sw      $a3,PRX_RI_AFTER($a0)
    sw      $s6,PRX_RI_END($a0)
    prr_save PRR_ANCHOR_OPEN,$t0,$t1,$t2
    prr_save PRR_ANCHOR_CLOSE,$t4,$t5,$t6
    prr_save PRR_OPEN,$t7,$t8,$t9
    prr_save PRR_CLOSE,$a1,$a2,$at
    sw      $t3,PRR_ANCHOR_VALUE($a0)
    /* Keep zero witnesses for the two ordinary post-boot PIF reads. */
    sltu    $v0,$zero,$v0
    sltu    $v1,$zero,$v1
    sltu    $s5,$zero,$s5
    sltu    $s8,$zero,$s8
    sw      $v0,PRR_FIRST_VALUE($a0)
    sw      $v1,PRR_SECOND_VALUE($a0)
    sw      $s5,PRR_FIRST_USE($a0)
    sw      $s8,PRR_SECOND_USE($a0)
    sw      $s7,PRX_REG($a0)
    sw      $gp,PRX_REG_USE($a0)
    lw      $t0,24($s3)
    lw      $t1,8($s4)
    mfc0    $t2,$9
    sw      $t0,PRR_POST_STATUS($a0)
    sw      $t1,PRR_POST_MI($a0)
    sw      $t2,PRR_POST_COUNT($a0)
    ori     $t0,$zero,1
    sw      $t0,PRX_DONE($a0)
.Lprx_restore:
    sw      $s0,PRR_PRE_STATUS($a0)
    sw      $s1,PRR_PRE_MI($a0)
    sw      $s2,PRR_QUIET_START($a0)
    prr_restore_registers
    daddiu  $sp,$sp,48
    ld      $s6,0($sp)
    ld      $s7,8($sp)
    ld      $gp,16($sp)
    ld      $s8,24($sp)
    jr      $ra
     daddiu $sp,$sp,32

prx_entry:
    daddiu  $sp,$sp,-32
    sd      $s6,0($sp)
    sd      $s7,8($sp)
    sd      $gp,16($sp)
    sd      $s8,24($sp)
    lw      $s6,PRX_ADDRESS($a0)
    move    $s7,$zero
    move    $v1,$zero
    b       prx_image
     nop
    .balign 32
prx_end:

prx_ops:
    lw      $v0,0($a1)
    lw      $v1,0($a2)
    lw      $s7,0($s6)
    or      $gp,$s7,$zero
    or      $gp,$gp,$zero
