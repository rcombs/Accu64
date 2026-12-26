#include "icache_vi_rows_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.110.vi_rows,"a",@progbits
    .balign 32
    .globl vrw_image

/* a0 = target VI_CURRENT, a1 = stamps, a2 = KSEG1 word, a3 = loop count.
   Do all stack traffic before warming or after the dependent read.
   VR4300 UM §§4.6.5, 6.3.3, 6.3.6 and 11.3.3. */
vrw_image:
    addiu   $sp,$sp,-80
    .set off,0
    .irp reg,16,17,18,19,20,21,22,23,30,31
    sd      $\reg,off($sp)
    .set off,off+8
    .endr

    /* Arm the preceding line and warm the complete image. The A
       primer is the last CPU RAM request before the measured LW. */
    lui     $t0,0xa440
    addiu   $t1,$a0,-2
    sw      $t1,12($t0)
    sw      $zero,16($t0)
    sync
    li      $t1,VRW_CODE
    addiu   $t2,$t1,VRW_BYTES
1:  cache   0x14,0($t1)
    addiu   $t1,$t1,32
    bne     $t1,$t2,1b
     nop
    li      $t1,VRW_PRIME
    cache   0x14,0($t1)
    sync
    mfc0    $t1,$13
    andi    $t1,$t1,1024
    bnez    $t1,9f
     ori    $t2,$zero,4096

    /* Poll every six clocks. Date the winning poll in its branch
       delay slot. Rearm IP2 without another RAM access. */
2:  mfc0    $t1,$13
    andi    $t1,$t1,1024
    bnez    $t1,3f
     mfc0   $v1,$9
    bnez    $t2,2b
     addiu  $t2,$t2,-1
    b       9f
     nop
3:  sw      $a0,12($t0)
    sw      $zero,16($t0)
    sync

    /* The 2962-Count gate and seven NOPs center the 21 samples on
       the next edge. Move the NOPs by four clocks either way to test
       the one-line ±500 ppm allowance. See docs/cpu.md (VRW1). */
    addiu   $v1,$v1,2962
4:  mfc0    $v0,$9
    subu    $v0,$v0,$v1
    bltz    $v0,4b
     nop
    .rept 7
    nop
    .endr
    mfc0    $v0,$9
    nop
    nop
    mfc0    $v1,$9
    .irp reg,1,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,30,31
    mfc0    $\reg,$13
    .endr

    /* LW issues 29 or 221 clocks from the first Cause read. */
    beqz    $a3,6f
     nop
5:  addiu   $a3,$a3,-1
    bnez    $a3,5b
     nop
6:  .rept 6
    nop
    .endr
    lw      $a2,0($a2)
    or      $a2,$a2,$zero
    mfc0    $a0,$9
    mfc0    $a3,$9

    sw      $v0,0($a1)
    sw      $v1,4($a1)
    sw      $a0,8($a1)
    sw      $a3,12($a1)
    sw      $a2,16($a1)
    .set off,20
    .irp reg,1,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,30,31
    sw      $\reg,off($a1)
    .set off,off+4
    .endr
    b       8f
     ori    $v0,$zero,1
9:  or      $v0,$zero,$zero
8:  .set off,0
    .irp reg,16,17,18,19,20,21,22,23,30,31
    ld      $\reg,off($sp)
    .set off,off+8
    .endr
    jr      $ra
     addiu  $sp,$sp,80
    .org vrw_image + VRW_BYTES
    .set pop
