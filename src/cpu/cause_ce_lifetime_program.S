#include "cause_ce_lifetime_layout.h"

    .set noreorder
    .set noat
    .section .rodata.cause_ce_lifetime,"a",@progbits
    .balign 32
    .globl cause_ce_image

/* t0 = sample, t1 = quiet kernel Status with CU1 enabled,
   t2 = Cause write word, t3 = semantic fallback vector, t7 = exit.
   All three observation bodies, including the exception vector target,
   execute out of the installed image. */
cause_ce_image:
    mfc0  $a0,$13
    li    $v0,CCE_CODE
    addiu $a1,$v0,CCE_IMAGE_BYTES
1:  cache 0x14,0($v0)
    addiu $v0,$v0,32
    bne   $v0,$a1,1b
     nop
    li    $v0,CCE_VECTOR
    cache 0x14,0($v0)
    sw    $a0,CCE_START($t0)
    ori   $v1,$zero,0

    .org cause_ce_image + CCE_FIRST_PC
    nop                         /* First fault or taken branch. */
    nop                         /* First fault in the delay-slot arm. */
    .org cause_ce_image + CCE_FIRST_RETURN
    mfc0  $a1,$13               /* Alternatively the independent ALU/COP1 slot. */
    nop                         /* Replacement tap when a successor runs first. */
    mfc0  $a2,$12
    sw    $a1,CCE_RETURN($t0)
    sw    $v1,CCE_SUCCESSOR_VALUE($t0)
    sw    $a2,CCE_STATUS_OUT($t0)

    ori   $v1,$zero,CCE_ALU_MARKER
    mfc0  $a1,$13
    sw    $v1,CCE_ALU_VALUE($t0)
    sw    $a1,CCE_ALU($t0)
    mfc1  $v1,$f0
    mfc0  $a1,$13
    sw    $v1,CCE_COP1_VALUE($t0)
    sw    $a1,CCE_COP1($t0)

    .org cause_ce_image + CCE_WRITE_PC
    or    $zero,$t2,$zero        /* Alternatively MTC0 Cause. */
    nop
    nop
    nop
    mfc0  $a1,$13
    lui   $v0,0xdfff
    ori   $v0,$v0,0xffff
    sw    $a1,CCE_AFTER_WRITE($t0)
    .org cause_ce_image + CCE_DISABLE_PC
    and   $v0,$v0,$t1
    nop                         /* Disable CU1 for a second COP1-unusable fault. */
    .rept 6
    nop
    .endr
    mfc0  $a1,$13
    nop
    nop
    sw    $a1,CCE_SECOND_BEFORE($t0)
    .org cause_ce_image + CCE_SECOND_PC
    nop                         /* Second fault or control. */
    .org cause_ce_image + CCE_SECOND_RETURN
    mfc0  $a1,$13
    ori   $v0,$zero,CCE_COMPLETE_MARKER
    sw    $a1,CCE_SECOND_OUT($t0)
    jr    $t7
     sw   $v0,CCE_COMPLETE($t0)

    .org cause_ce_image + CCE_HANDLER_PC
    mfc0  $a0,$13
    mfc0  $k1,$14
    li    $v0,CCE_CODE + CCE_FIRST_PC
    addiu $a2,$t0,CCE_FIRST_FRAME
    beq   $k1,$v0,2f
     addiu $a1,$k1,8             /* Both first-fault forms resume at 0x68. */
    li    $v0,CCE_CODE + CCE_SECOND_PC
    bne   $k1,$v0,3f
     addiu $a2,$t0,CCE_SECOND_FRAME
    addiu $a1,$k1,4
2:  lw    $v0,CCE_HITS($a2)
    bnez  $v0,3f                 /* Bound recovery even on a bad ERET. */
     nop
    mfc0  $k0,$12
    ori   $v0,$zero,1
    sw    $a0,CCE_ENTRY($a2)
    sw    $k1,CCE_EPC($a2)
    sw    $k0,CCE_STATUS($a2)
    sw    $v0,CCE_HITS($a2)
    ori   $k0,$t1,2
    mtc0  $k0,$12
    mtc0  $a1,$14
    .rept 7
    nop
    .endr
    mfc0  $a0,$13
    nop
    nop
    sw    $a0,CCE_PRE_ERET($a2)
    eret
    nop
3:  jr    $t3                    /* Preserve an unexpected frame and stop. */
     ori  $k1,$zero,2
    .org cause_ce_image + CCE_IMAGE_BYTES
