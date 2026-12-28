#include "boot_sp_absent_read.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.boot_sp_absent_read,"a",@progbits
    .balign 4
    .globl car_image, car_templates
car_image:
    lw      $t8,CAR_STORE_ADDRESS($a3)
    lui     $t4,(CAR_STORE_WORD >> 16)
    ori     $t4,$t4,(CAR_STORE_WORD & 0xffff)
    or      $t6,$zero,$zero
    .org car_image + CAR_PRED_SLOT - 12
    /* VR4300 manual §6.3.3. Two independent SP fetches separate the
       opening Count from the first possible store. */
    mfc0    $t0,$9
    nop
    nop
    .org car_image + CAR_PRED_SLOT
1:  or      $zero,$t4,$zero
    .org car_image + CAR_LOAD_SLOT
    or      $t1,$a1,$zero
    nop
    nop
    nop
    xor     $t2,$t1,$a1
    or      $t6,$t6,$t2
    addiu   $a2,$a2,-1
    bnez    $a2,1b
     nop
    mfc0    $t3,$9
    mfc0    $t5,$9
    sync
    /* The explicit dependent LW from local DMEM witnesses the store
       path in every arm. SYNC is a fixed compatibility slot (Ch. 16). */
    lw      $t7,0($t8)
    or      $t7,$t7,$zero
    mfc0    $t9,$9
    sw      $t0,CAR_OPEN($a3)
    sw      $t3,CAR_COMPLETE($a3)
    sw      $t5,CAR_DRAIN_OPEN($a3)
    sw      $t9,CAR_DRAIN_CLOSE($a3)
    sw      $t1,CAR_LOADED($a3)
    sw      $t7,CAR_DRAINED($a3)
    jr      $ra
     sw     $t6,CAR_MISMATCH($a3)
    .org car_image + BST_CODE_BYTES

car_templates:
    sw      $t4,0($t8)
    lw      $t1,0($a0)
    .set pop
