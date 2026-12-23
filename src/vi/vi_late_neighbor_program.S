#include "vi_late_neighbor_layout.h"

    .section .rodata.vln_image,"a",@progbits
    .set push
    .set noreorder
    .balign 32
    .globl vln_image, vln_image_end
vln_image:
    move    $v1,$ra
    addiu   $t0,$a1,vln_image_end-vln_image
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t0,1b
     nop
    move    $t0,$a0
    addiu   $t1,$a0,VLN_CLOCK_BYTES
2:  sw      $zero,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,2b
     nop
    sync

    lui     $t8,0xa440
    lui     $t0,0xa470
    lw      $t0,16($t0)
    sw      $t0,VLN_RI_BEFORE($a0)
    mfc0    $a2,$9
    lui     $a3,0x10

    .macro vln_edge line,slot
    bal     .Lvln_edge
     li     $t9,\line
    sw      $t3,8*\slot($a0)
    sw      $t2,8*\slot+4($a0)
    .endm
    vln_edge 16,0
    vln_edge 84,1
    vln_edge 158,2
    vln_edge 160,3

    /* The CURRENT 160 edge precedes the only active line. Do not put
       an MMIO or RDRAM request on the bus during scanout. Count runs
       at half the CPU clock (VR4300 User's Manual 6.3.3). */
    addiu   $t5,$t2,VLN_QUIET_COUNT
3:  mfc0    $t6,$9
    subu    $t0,$t6,$t5
    bltz    $t0,3b
     nop
    sw      $t6,VLN_RESUME($a0)
    vln_edge 344,4
    vln_edge 500,5
    lw      $t0,0($t8)
    sw      $zero,0($t8)
    sync
    mfc0    $t2,$9
    lui     $t1,0xa470
    lw      $t1,16($t1)
    sw      $t0,VLN_CONTROL($a0)
    sw      $t2,VLN_STOP($a0)
    sw      $t1,VLN_RI_AFTER($a0)
    jr      $v1
     li     $v0,1

.Lvln_edge:
    li      $t7,-2
4:  mfc0    $t1,$9
    lw      $t0,16($t8)
    andi    $t0,$t0,1022
    mfc0    $t2,$9
    beq     $t0,$t9,5f
     subu   $t4,$t2,$a2
    move    $t7,$t0
    sltu    $t4,$t4,$a3
    bnez    $t4,4b
     move   $t3,$t1
    b       .Lvln_fail
     nop
5:  addiu   $t7,$t7,2
    beq     $t7,$t9,6f
     nop
.Lvln_fail:
    jr      $v1
     move   $v0,$zero
6:  jr      $ra
     nop
    .purgem vln_edge
    .balign 32
vln_image_end:
    .set pop
