#include "ai_restart_train_layout.h"

    .set mips3
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.121.ai_restart_train_program,"a",@progbits
    .balign 32
    .globl accu_ai_restart_train_program
accu_ai_restart_train_program:
    lui     $a3,0xa450
1:  mfc0    $t0,$9
    subu    $t1,$t0,$a1
    bltz    $t1,1b
     nop
    lui     $t9,0xa440
    lw      $t9,16($t9)
    /* AIS2's adjacent Count/STATUS pair, then the real LEN offer. */
    mfc0    $t0,$9
    lw      $t1,12($a3)
    mfc0    $t2,$9
    lw      $t3,12($a3)
    mfc0    $t4,$9
    mfc0    $t5,$9
    sw      $a2,4($a3)
    sync
    mfc0    $t6,$9
    lw      $t7,4($a3)
    mfc0    $t8,$9
    sw      $t0,0($a0)
    sw      $t1,4($a0)
    sw      $t2,8($a0)
    sw      $t3,12($a0)
    sw      $t4,16($a0)
    sw      $t5,20($a0)
    sw      $t6,24($a0)
    sw      $t7,28($a0)
    sw      $t9,36($a0)
    jr      $ra
     sw     $t8,32($a0)

    .org accu_ai_restart_train_program + ART_LEN_ENTRY
    lui     $a3,0xa450
    move    $t4,$zero
    move    $t5,$zero
    /* Keep the last qualifying old LEN and the first lower LEN in
       registers. The only MMIO in this bounded window is AI_LEN. */
    .balign 32
2:  mfc0    $t0,$9
    lw      $t1,4($a3)
    mfc0    $t2,$9
    sltu    $t3,$t1,$a1
    bnez    $t3,4f
     subu   $t3,$t2,$a2
    bne     $t1,$a1,3f
     nop
    move    $t4,$t0
    move    $t5,$t2
3:  bltz    $t3,2b
     nop
4:  sw      $t4,0($a0)
    sw      $t5,4($a0)
    sw      $t0,8($a0)
    sw      $t2,12($a0)
    jr      $ra
     sw     $t1,16($a0)
    .org accu_ai_restart_train_program + ART_REWRITE_ENTRY
    lui     $a3,0xa450
    ori     $v0,$zero,1520
5:  mfc0    $t0,$9
    subu    $t1,$t0,$a1
    bltz    $t1,5b
     nop
    mfc0    $t0,$9
    lw      $t1,12($a3)
    mfc0    $t2,$9
    lw      $t3,12($a3)
    mfc0    $t4,$9
    beqz    $a2,6f
     mfc0   $t5,$9
    b       7f
     sw     $v0,16($a3)
6:  b       7f
     nop
7:  sync
    mfc0    $t6,$9
    mfc0    $t7,$9
    lw      $t8,12($a3)
    mfc0    $t9,$9
    lw      $v1,12($a3)
    mfc0    $v0,$9
    sw      $t0,0($a0)
    sw      $t1,4($a0)
    sw      $t2,8($a0)
    sw      $t3,12($a0)
    sw      $t4,16($a0)
    sw      $t5,20($a0)
    sw      $t6,24($a0)
    sw      $t7,28($a0)
    sw      $t8,32($a0)
    sw      $t9,36($a0)
    sw      $v1,40($a0)
    jr      $ra
     sw     $v0,44($a0)
    .org accu_ai_restart_train_program + ART_CODE_BYTES
