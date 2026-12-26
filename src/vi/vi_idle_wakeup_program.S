#include "vi_idle_wakeup_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl viw_image, viw_handler, viw_idle, viw_active

/* a0 is the fixed trace, a1 the masked Status and a2 the loop entry.
   After warming, use no stack, data or code from outside the image,
   vector, trace and two MMIO blocks until ERET. */
viw_image:
    li      $t0,VIW_CODE
    addiu   $t1,$t0,VIW_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    li      $t0,VIW_VECTOR
    cache   0x14,0($t0)
    move    $t0,$a0
    addiu   $t1,$t0,VIW_LIVE_BYTES
2:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    sltu    $t2,$t0,$t1
    bnez    $t2,2b
     nop

    lui     $a3,0xa440
    li      $t8,VIW_EDGE_LIMIT
    mfc0    $t9,$9
    mfc0    $t0,$9
    lw      $t1,16($a3)
    mfc0    $t2,$9
4:  mfc0    $t3,$9
    lw      $t4,16($a3)
    mfc0    $t5,$9
    andi    $t6,$t1,0x3fe
    xori    $t6,$t6,VIW_ANCHOR-2
    bnez    $t6,5f
     andi   $t6,$t4,0x3fe
    xori    $t6,$t6,VIW_ANCHOR
    beqz    $t6,6f
     nop
5:  subu    $t6,$t5,$t9
    sltu    $t6,$t6,$t8
    move    $t0,$t3
    move    $t1,$t4
    bnez    $t6,4b
     move   $t2,$t5
    jr      $ra
     nop

6:  sw      $t0,VIW_LAST_LO($a0)
    sw      $t1,VIW_LAST_LINE($a0)
    sw      $t2,VIW_LAST_HI($a0)
    sw      $t3,VIW_FIRST_LO($a0)
    sw      $t4,VIW_FIRST_LINE($a0)
    sw      $t5,VIW_FIRST_HI($a0)
    addiu   $t0,$t5,VIW_WATCH_AGE
    mtc0    $t0,$11
    sw      $t0,VIW_WATCH($a0)
    lui     $t1,0xa430
    lw      $t2,8($t1)
    mfc0    $t3,$13
    sw      $t2,VIW_ARM_MI($a0)
    sw      $t3,VIW_ARM_CAUSE($a0)

    /* Reference both launches to the same observed VI edge, without
       selecting a Count half or a CPU/RCP phase. */
    addiu   $t5,$t5,VIW_LAUNCH_AGE
    ori     $t9,$a1,VIW_ENABLED
    move    $t0,$zero
7:  mfc0    $t1,$9
    subu    $t2,$t1,$t5
    bltz    $t2,7b
     nop
    mfc0    $t1,$9
    sw      $t1,VIW_ENABLE($a0)
    mtc0    $t9,$12
    nop
    nop
    nop
    mfc0    $t1,$9
    sw      $t1,VIW_LAUNCH($a0)
    jr      $a2
     nop

    .balign 32
viw_idle:
.Lidle:
    beq     $zero,$zero,.Lidle
     nop
viw_active:
.Lactive:
    addiu   $t0,$t0,1
    b       .Lactive
     nop

    .balign 32
viw_handler:
    /* The general-vector jump delay slot captures Count before any
       hardware register access. EPC/BD identify the interrupted slot
       (VR4300 UM §§6.4.9, 6.4.11 and 6.4.18). */
    sw      $k1,VIW_ENTRY($a0)
    sw      $t0,VIW_WORK($a0)
    mfc0    $t0,$13
    mfc0    $t1,$14
    mfc0    $t2,$12
    sw      $t0,VIW_CAUSE($a0)
    sw      $t1,VIW_EPC($a0)
    sw      $t2,VIW_STATUS($a0)
    lui     $t3,0xa430
    lw      $t0,8($t3)
    lw      $t1,16($a3)
    sw      $t0,VIW_MI($a0)
    sw      $t1,VIW_BEAM($a0)
    sw      $zero,16($a3)
    sync
    lw      $t0,8($t3)
    sw      $t0,VIW_ACK_MI($a0)
    mfc0    $t1,$9
    lui     $t2,0x4000
    addu    $t1,$t1,$t2
    mtc0    $t1,$11
    li      $t2,VIW_CODE
    addiu   $t2,$t2,.Lresume-viw_image
    mtc0    $t2,$14
    ori     $t2,$a1,2
    mtc0    $t2,$12
    nop
    nop
    nop
    mfc0    $t0,$13
    sw      $t0,VIW_ACK_CAUSE($a0)
    eret
     nop

.Lresume:
    mfc0    $t0,$9
    mfc0    $t1,$12
    sw      $t0,VIW_RESUME($a0)
    sw      $t1,VIW_RESUME_STATUS($a0)
    ori     $t0,$zero,1
    jr      $ra
     sw     $t0,VIW_COMPLETE($a0)

    .org viw_image+VIW_CODE_BYTES
    .set pop
