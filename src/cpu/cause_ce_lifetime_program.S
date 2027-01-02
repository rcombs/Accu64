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
    .macro cce_open bytes
    mfc0  $a0,$13
    li    $v0,CCE_CODE
    addiu $a1,$v0,\bytes
1:  cache 0x14,0($v0)
    addiu $v0,$v0,32
    bne   $v0,$a1,1b
     nop
    li    $v0,CCE_VECTOR
    cache 0x14,0($v0)
    sw    $a0,CCE_START($t0)
    ori   $v1,$zero,0
    .endm

cause_ce_image:
    cce_open CCE_IMAGE_BYTES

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

    .balign 32
    .globl cause_ce_interrupt_image
/* The caller installs the original first fault at the same PC.
   t2 is the Compare offset, and the caller patches the IE bit and the
   runway. From the Count reference through entry there are no data
   accesses until the vector has captured Cause, Count and EPC. */
cause_ce_interrupt_image:
    cce_open CCEI_IMAGE_BYTES
    .org cause_ce_interrupt_image + CCEI_ENABLE
    ori   $t5,$t1,0x8001        /* Enable only IP7, or keep IE clear. */
    ori   $v1,$zero,0
    mfc0  $a1,$9
    nop
    nop
    addu  $t6,$a1,$t2
    mtc0  $t6,$11

    .org cause_ce_interrupt_image + 0xd8
    mfc0  $a2,$13               /* Pending IP7 before delivery is enabled. */
    mfc0  $a0,$11
    .org cause_ce_interrupt_image + CCEI_RUNWAY - 40
    mfc0  $t8,$9
    nop
    nop
    mfc0  $t9,$9
    nop
    nop
    mfc0  $a3,$9
    nop
    nop
    mtc0  $t5,$12
    .rept CCEI_WORDS
    nop
    .endr

    mfc0  $t4,$13               /* Retained Cause after ERET or masked expiry. */
    mfc0  $t5,$12
    mtc0  $t1,$12
    sw    $a1,CCEI_ARM($t0)
    sw    $t6,CCEI_COMPARE($t0)
    sw    $a0,CCEI_READBACK($t0)
    sw    $a2,CCEI_PENDING($t0)
    sw    $t8,CCEI_OPEN($t0)
    sw    $t9,CCEI_OPEN+4($t0)
    sw    $a3,CCEI_OPEN+8($t0)
    sw    $t4,CCEI_RETURN($t0)
    sw    $t5,CCEI_STATUS($t0)
    sw    $v1,CCEI_FINAL($t0)
    mtc0  $t6,$11
    nop
    nop
    nop
    mfc0  $t4,$13
    nop
    nop
    jr    $t7
     sw   $t4,CCEI_ACK($t0)

    .org cause_ce_interrupt_image + CCE_HANDLER_PC
    /* k0 sampled Cause in the fixed vector jump's delay slot. */
    mfc0  $t4,$9
    nop
    nop
    mfc0  $t5,$9
    nop
    nop
    mfc0  $v0,$9
    mfc0  $k1,$14
    li    $at,CCE_CODE + CCE_FIRST_PC
    beq   $k1,$at,1f
     nop
    sw    $t4,CCEI_CLOCK($t0)
    sw    $t5,CCEI_CLOCK+4($t0)
    sw    $v0,CCEI_CLOCK+8($t0)
    addiu $at,$t0,CCEI_FRAME
    mfc0  $v0,$12
    sw    $k0,CCE_ENTRY($at)
    sw    $k1,CCE_EPC($at)
    sw    $v0,CCE_STATUS($at)
    sw    $v1,CCEI_PREFIX($t0)
    lw    $v0,CCE_HITS($at)
    ori   $k0,$t1,2
    mtc0  $t6,$11               /* Acknowledge IP7 while EXL is set. */
    mtc0  $k0,$12
    addiu $v0,$v0,1
    sw    $v0,CCE_HITS($at)
    li    $t4,CCE_CODE + CCEI_RUNWAY
    subu  $t4,$k1,$t4
    sltiu $v0,$t4,4*CCEI_WORDS
    beqz  $v0,2f
     andi $t4,$t4,3
    beqz  $t4,3f                /* ERET to the interrupted runway word. */
     nop
2:  li    $k1,CCE_CODE + CCEI_END
    mtc0  $k1,$14               /* Keep an invalid frame bounded for export. */
    b     3f
     nop

1:  addiu $at,$t0,CCE_FIRST_FRAME
    lw    $t4,CCE_HITS($at)
    bnez  $t4,4f
     nop
    mfc0  $v0,$12
    ori   $t4,$zero,1
    sw    $k0,CCE_ENTRY($at)
    sw    $k1,CCE_EPC($at)
    sw    $v0,CCE_STATUS($at)
    sw    $t4,CCE_HITS($at)
    ori   $v0,$t1,2
    mtc0  $v0,$12
    addiu $k1,$k1,8
    mtc0  $k1,$14
3:  .rept 7
    nop
    .endr
    mfc0  $k0,$13
    nop
    nop
    sw    $k0,CCE_PRE_ERET($at)
    eret
    nop
4:  jr    $t3
     ori  $k1,$zero,2
    .org cause_ce_interrupt_image + CCEI_IMAGE_BYTES
