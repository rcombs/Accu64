#include "si_eeprom_irq_layout.h"

    .set noreorder
    .set noat
    .section .text.accu64.after_scopes.final.2.si_eeprom_irq_body,"ax",@progbits
    .balign 32
    .globl si_eirq_body, si_eirq_slide, si_eirq_vector, si_eirq_resume, si_eirq_end
    .globl si_eirq_hot, si_eirq_hot_end, si_eirq_wait, si_eirq_wait_end
si_eirq_body:
    /* Fixed copied body. a0 is a warmed cached record. The handler may
       change v0/v1, t8/t9 and k0/k1. Foreground state lives elsewhere. */
    lw      $a1,EIRQ_MODE($a0)
    lw      $a2,EIRQ_MASKED($a0)
    lw      $a3,EIRQ_DIRECTION($a0)
    lw      $t8,EIRQ_SLIDE($a0)
    lw      $t9,EIRQ_CODE_END($a0)
    addiu   $v0,$t9,-(si_eirq_end-si_eirq_body)
1:  cache   0x14,0($v0)
    addiu   $v0,$v0,32
    bne     $v0,$t9,1b
     nop
    lui     $v0,0x8000
    cache   0x14,0x180($v0)
    move    $v1,$zero
    move    $t4,$zero
    lui     $t5,0x1
    lui     $t0,0xa480
    lui     $t1,0x1fc0
    ori     $t1,$t1,0x07c0
    sltu    $v0,$zero,$a1
    or      $v0,$a2,$v0
    mtc0    $v0,$12
    lw      $v0,EIRQ_DEADLINE($a0)
    nop
    nop
1:  mfc0    $t6,$9
    subu    $t6,$t6,$v0
    bltz    $t6,1b
     nop
2:  jr      $t8
     addu   $t6,$t6,$v0
    .rept 16
    nop
    .endr
si_eirq_slide:
    nop
    nop
    nop
    mfc0    $t2,$9
    sw      $t1,0($a3)
    sync
    mfc0    $t3,$9
    move    $a3,$t6
    beqz    $a1,5f
     mfc0   $t7,$9
    addiu   $v0,$zero,EIRQ_WAIT
    sltu    $v0,$a1,$v0
    beqz    $v0,3f
     nop

si_eirq_hot:
    addiu   $t4,$t4,7
    addiu   $t4,$t4,11
    addiu   $t4,$t4,13
    addiu   $t5,$t5,-1
    beqz    $t5,4f
     nop
    beqz    $v1,si_eirq_hot
     nop
si_eirq_hot_end:
    b       4f
     nop
3:  lui     $t5,2
    addu    $t5,$t3,$t5
si_eirq_wait:
    mfc0    $t6,$9
    subu    $t6,$t6,$t5
    bgez    $t6,4f
     nop
    beqz    $v1,si_eirq_wait
     nop
si_eirq_wait_end:
4:  mfc0    $v0,$9
    mtc0    $a2,$12
    sw      $v0,EIRQ_FOREGROUND($a0)
    sw      $t4,EIRQ_SUM($a0)
    mfc0    $v0,$12
    sw      $v0,EIRQ_EXIT_STATUS($a0)
    b       8f
     nop

    /* Separate IRQ-only control. No CPU interrupt can enter here. */
5:  lui     $t8,0xa430
    lui     $t5,2
    move    $t4,$t3
6:  mfc0    $v0,$9
    lw      $t9,8($t8)
    mfc0    $v1,$9
    andi    $t6,$t9,2
    bnez    $t6,7f
     subu   $t6,$v1,$t3
    sltu    $t6,$t6,$t5
    bnez    $t6,6b
     move   $t4,$v0
    move    $v1,$zero
7:  sw      $t4,EIRQ_RAW_LO($a0)
    sw      $v1,EIRQ_RAW_HI($a0)
    sw      $t9,EIRQ_RAW_MI($a0)
8:  sw      $a3,EIRQ_GATE($a0)
    sw      $t2,EIRQ_ISSUE_LO($a0)
    sw      $t3,EIRQ_ISSUE_HI($a0)
    sw      $t7,EIRQ_WORK($a0)
    jr      $ra
     nop

    .balign 32
si_eirq_vector:
    /* The vector's delay slot already sampled Count. Read Cause and EPC
       before ACK. This path has no MMIO read before the ACK store. */
    mfc0    $t8,$13
    mfc0    $t9,$14
    mfc0    $v0,$9
    sw      $zero,24($t0)
    mfc0    $k0,$9
    sw      $k1,EIRQ_ENTRY($a0)
    sw      $t8,EIRQ_CAUSE($a0)
    sw      $t9,EIRQ_EPC($a0)
    sw      $v0,EIRQ_ACK_LO($a0)
    sw      $k0,EIRQ_ACK_HI($a0)
    mfc0    $k1,$12
    addiu   $t8,$zero,EIRQ_ACK
    sw      $k1,EIRQ_HANDLER_STATUS($a0)
    beq     $a1,$t8,5f
     addiu  $t8,$zero,EIRQ_ACK_WAIT
    bne     $a1,$t8,4f
     nop
5:

    /* The ACK-observer arm brackets the first read returning clear;
       its bus wait is intentionally outside the fast delivery arm. */
    sync
    lui     $t8,0xa430
    move    $v1,$v0
    addiu   $v0,$v0,2048
1:  mfc0    $k0,$9
    lw      $k1,8($t8)
    andi    $t1,$k1,2
    beqz    $t1,2f
     subu   $t1,$k0,$v0
    bltz    $t1,1b
     move   $v1,$k0
    b       3f
     move   $t1,$zero
2:  mfc0    $t1,$9
3:  sw      $v1,EIRQ_CLEAR_LO($a0)
    sw      $t1,EIRQ_CLEAR_HI($a0)
    sw      $k1,EIRQ_CLEAR_MI($a0)
4:  lw      $k0,EIRQ_RESUME_PC($a0)
    ori     $k1,$a2,2
    mtc0    $k0,$14
    mtc0    $k1,$12
    nop
    nop
    mfc0    $k1,$9
    sw      $k1,EIRQ_ERET($a0)
    eret
     nop
si_eirq_resume:
    /* This Count read is the first instruction executed after ERET.
       Replay the interrupted EPC, including branches interrupted with BD. */
    mfc0    $k1,$9
    sw      $k1,EIRQ_RESUME($a0)
    jr      $t9
     addiu  $v1,$zero,1
    .balign 32
si_eirq_end:
