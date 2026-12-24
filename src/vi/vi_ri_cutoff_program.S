#include "vi_ri_cutoff_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.vi_ri_cutoff_image,"a",@progbits
    .balign 32
    .globl accu_vi_ri_cutoff_image, accu_vi_ri_cutoff_end, accu_vi_ri_cutoff_read
accu_vi_ri_cutoff_image:
    move    $t0,$sp
    addiu   $sp,$a0,BSC_STACK_TOP-80
    sd      $t0,0($sp)
    sd      $ra,8($sp)
    sd      $s0,16($sp)
    sd      $s1,24($sp)
    sd      $s2,32($sp)
    sd      $s3,40($sp)
    sd      $s4,48($sp)
    sd      $s5,56($sp)
    sd      $s6,64($sp)
    sd      $s7,72($sp)
    move    $s0,$a0
    move    $s1,$a1
    move    $s2,$a2
    move    $s3,$a3
    bal     1f
     lui    $s4,0xa440
1:  addiu   $t0,$ra,.Lwarm-1b
    addiu   $t1,$ra,accu_vi_ri_cutoff_end-1b
    addiu   $s7,$ra,.Lopen-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop

    .balign 32
.Lwarm:
    /* Preceding beam edge brackets the shared compare-line phase. */
    bal     .Ledge
     addiu  $a1,$s3,-2
    beqz    $v0,.Ldone
     nop
    sw      $t4,BSC_ANCHOR+0($s0)
    sw      $t2,BSC_ANCHOR+4($s0)
    sw      $t5,BSC_ANCHOR+8($s0)
    sw      $t6,BSC_ANCHOR+12($s0)
    sw      $t3,BSC_ANCHOR+16($s0)
    sw      $t7,BSC_ANCHOR+20($s0)
    subu    $t0,$t7,$t4
    srl     $t0,$t0,1
    addu    $t0,$t0,$t4
    addiu   $t0,$t0,BSC_LINE_PERIOD
    sra     $s5,$s1,1
    addu    $s5,$s5,$t0
    andi    $s6,$s1,1
    sw      $s5,BSC_GATE($s0)
    lui     $s1,0xa470
    addiu   $t1,$s5,-384
3:  mfc0    $t0,$9
    subu    $t0,$t0,$t1
    bltz    $t0,3b
     nop
    lw      $t0,16($s1)
    lw      $t1,16($s4)
    sw      $t0,BSC_RI_BEFORE($s0)
    sw      $t1,BSC_VI_BEFORE($s0)

    /* PDR1's Count-half gate (VR4300 manual §6.3.3). The last stamp is
       24 clocks beyond the second phase-detection stamp plus padding. */
    addiu   $t5,$s5,-48
4:  mfc0    $t0,$9
    subu    $t0,$t0,$t5
    bltz    $t0,4b
     ori    $t7,$zero,2
    mfc0    $t2,$9
    nop
    nop
    mfc0    $t3,$9
    nop
    nop
    subu    $t2,$t3,$t2
    subu    $t2,$t7,$t2
    subu    $t4,$s5,$t3
    sll     $t4,$t4,1
    addu    $t4,$t4,$s6
    subu    $t4,$t4,$t2
    addiu   $t4,$t4,-24
    sltiu   $t0,$t4,BSC_PAD_CLOCKS+1
    beqz    $t0,.Ldone
     sll    $t4,$t4,2
    subu    $t9,$s7,$t4
    jr      $t9
     nop
    .rept BSC_PAD_CLOCKS
    nop
    .endr
.Lopen:
    mfc0    $a0,$9
    nop
    nop
    mfc0    $a1,$9
    nop
    nop
    nop
    nop
    mfc0    $a2,$9
accu_vi_ri_cutoff_read:
    lw      $t3,0($s2)
    move    $t4,$t3
    mfc0    $t5,$9
    sw      $a0,BSC_PHASE+0($s0)
    sw      $a1,BSC_PHASE+4($s0)
    sw      $a2,BSC_PHASE+8($s0)
    sw      $t4,BSC_VALUE($s0)
    sw      $t5,BSC_CLOSE($s0)

    /* Let the line settle before any post-compare bus read. */
    addiu   $t1,$s5,384
5:  mfc0    $t0,$9
    subu    $t0,$t0,$t1
    bltz    $t0,5b
     nop
    lw      $t0,16($s1)
    lw      $t1,16($s4)
    sw      $t0,BSC_RI_AFTER($s0)
    sw      $t1,BSC_VI_AFTER($s0)
    bal     .Ledge
     addiu  $a1,$s3,2
    beqz    $v0,.Ldone
     nop
    sw      $t4,BSC_FOLLOW+0($s0)
    sw      $t2,BSC_FOLLOW+4($s0)
    sw      $t5,BSC_FOLLOW+8($s0)
    sw      $t6,BSC_FOLLOW+12($s0)
    sw      $t3,BSC_FOLLOW+16($s0)
    sw      $t7,BSC_FOLLOW+20($s0)
    sw      $v0,BSC_COMPLETE($s0)
.Ldone:
    ld      $t0,0($sp)
    ld      $ra,8($sp)
    ld      $s0,16($sp)
    ld      $s1,24($sp)
    ld      $s2,32($sp)
    ld      $s3,40($sp)
    ld      $s4,48($sp)
    ld      $s5,56($sp)
    ld      $s6,64($sp)
    ld      $s7,72($sp)
    jr      $ra
     move   $sp,$t0

.Ledge:
    lui     $t1,0x18
    mfc0    $t4,$9
    lw      $t2,16($s4)
    mfc0    $t5,$9
    addu    $t1,$t1,$t5
    addiu   $a3,$a1,-2
6:  mfc0    $t6,$9
    lw      $t3,16($s4)
    mfc0    $t7,$9
    xor     $t8,$t2,$a3
    xor     $t9,$t3,$a1
    or      $t8,$t8,$t9
    andi    $t8,$t8,0x3fe
    beqz    $t8,7f
     subu   $t9,$t7,$t1
    move    $t2,$t3
    move    $t4,$t6
    bltz    $t9,6b
     move   $t5,$t7
    jr      $ra
     move   $v0,$zero
7:  jr      $ra
     ori    $v0,$zero,1
    .balign 32
accu_vi_ri_cutoff_end:

    .globl accu_vi_ri_cutoff_ops
accu_vi_ri_cutoff_ops:
    mfc0    $t3,$13
    lw      $t3,0($s2)
    .set pop
