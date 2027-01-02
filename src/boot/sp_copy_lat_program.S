#include "sp_copy_lat_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.sp_copy_lat,"a",@progbits
    .balign 32
    .globl scl_image,scl_end,scl_entry,scl_short_entry
scl_image:
    /* a0 capture, a1 installed base, a2 Count origin, a3 phase. */
    daddiu  $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    move    $s0,$a2
    move    $t0,$a1
    addiu   $t1,$a1,scl_end-scl_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    addiu   $a2,$a1,.Lclose-scl_image

    /* No cacheable data or PI/RI register accesses from the last
       BANK read until the enclosing Count observations are complete. */
    lui     $t8,0xa470
    lui     $t4,1
    mfc0    $t0,$9
    addiu   $v1,$t0,20000
    mfc0    $s1,$9
    lw      $s3,16($t8)
2:  mfc0    $t0,$9
    lw      $s4,16($t8)
    mfc0    $s2,$9
    xor     $t1,$s3,$s4
    and     $t1,$t1,$s4
    and     $t1,$t1,$t4
    bnez    $t1,3f
     subu   $t2,$s2,$v1
    move    $s3,$s4
    bltz    $t2,2b
     move   $s1,$t0
    b       .Lrestore
     nop
3:  addiu   $t0,$s2,SCL_LEAD
4:  mfc0    $t1,$9
    subu    $t1,$t1,$t0
    bltz    $t1,4b
     nop

    addiu   $t9,$a1,.Lrunway-scl_image+20
    accu_count_phase_jump $s0
.Lrunway:
    .space  20
    b       .Lopen
     nop
.Lopen:
    /* 3/5 and 3/3 brackets resolve both Count halves (VR4300 UM §6.3.3). */
    mfc0    $s5,$9
    nop
    nop
    mfc0    $s6,$9
    nop
    nop
    nop
    nop
    mfc0    $s7,$9
    lui     $a1,0xa400
    addiu   $t7,$a1,0x40
scl_entry:
    addiu   $t9,$a1,0x3c
    move    $t4,$zero
    jr      $t9
     nop
.Lclose:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t7,$9
    /* The short profile scores this witness outside the timed stamps. */
    lui     $t8,0xa470
    lw      $v1,16($t8)
    mfc0    $t9,$9
    sw      $v1,SCL_END_RI($a0)
    sw      $t9,SCL_END_STAMP($a0)
    sw      $s5,SCL_OPEN($a0)
    sw      $s6,SCL_OPEN+4($a0)
    sw      $s7,SCL_OPEN+8($a0)
    sw      $t0,SCL_CLOSE($a0)
    sw      $t3,SCL_CLOSE+4($a0)
    sw      $t7,SCL_CLOSE+8($a0)
    sw      $t4,SCL_FIRST($a0)
    sw      $t5,SCL_EXIT($a0)
    sw      $t6,SCL_DRAIN($a0)
    sw      $t1,SCL_LOCAL_END($a0)
    sw      $t2,SCL_CART_END($a0)
    sw      $s1,SCL_EDGE($a0)
    sw      $s2,SCL_EDGE+4($a0)
    sw      $s3,SCL_RI($a0)
    sw      $s4,SCL_RI+4($a0)
    ori     $t0,$zero,1
    sw      $t0,SCL_DONE($a0)
.Lrestore:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     daddiu $sp,$sp,64
    .balign 32
scl_end:
scl_short_entry:
    addiu   $t9,$a1,SCL_PORTABLE_ENTRY
    .set pop
