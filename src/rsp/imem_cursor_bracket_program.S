#include "imem_cursor_bracket_layout.h"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.imem_cursor_bracket,"a",@progbits
    .balign 32
    .globl accu_wic_image, accu_wic_release, accu_wic_tap
accu_wic_image:
    /* a0 trace, a1 tap offset, a2 observer order, a3 age from BANK. */
    addiu   $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    move    $s0,$a0
    move    $s1,$a1
    move    $s2,$a2
    move    $s3,$a3
    lui     $s4,0xa404
    /* Select the two addresses before the BANK anchor.
       Both triplets use the exact same three load PCs. */
    xori    $a0,$s2,WIC_MEM_FIRST
    andi    $a0,$a0,1
    sll     $a0,$a0,2
    xori    $a1,$a0,4
    addu    $a0,$a0,$s4
    addu    $a1,$a1,$s4
    bal     .Lbase
     nop
.Lbase:
    addiu   $t0,$ra,accu_wic_image-.Lbase
    addiu   $t1,$t0,WIC_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync

    /* RI reads finish before the release. No RAM access occurs
       from the BANK anchor through the fixed tail. */
    sru_refresh_poll 4096
    move    $s5,$v0
    move    $s6,$t7
    beqz    $v1,.Lfailed
     addu   $t2,$t7,$s3
    mfc0    $t0,$13
    andi    $t0,$t0,0x400
    bnez    $t0,.Lfailed
     ori    $t1,$zero,WIC_RELEASE_WORD
2:  mfc0    $t0,$9
    nop
    subu    $t0,$t0,$t2
    bltz    $t0,2b
     nop
    mfc0    $s7,$9
accu_wic_release:
    sw      $t1,16($s4)
    sync
    mfc0    $s4,$9

    /* Cause brackets the resident program's BREAK without an
       SP or MI bus read. Keep its witness until after the DMA. */
    addu    $s1,$s1,$s7
    move    $a2,$s7
    ori     $t9,$zero,WIC_RELEASED | WIC_IRQ_SEEN
3:  mfc0    $t0,$9
    mfc0    $t1,$13
    mfc0    $a3,$9
    andi    $t1,$t1,0x400
    bnez    $t1,.Lirq
     subu   $t2,$a3,$s7
    sltiu   $t2,$t2,1024
    bnez    $t2,3b
     move   $a2,$t0
    move    $a3,$zero
    ori     $t9,$zero,WIC_RELEASED
.Lirq:
    ori     $v0,$zero,WIC_DRY
    beq     $s2,$v0,.Lquiet
     nop
4:  mfc0    $v0,$9
    nop
    subu    $v0,$v0,$s1
    bltz    $v0,4b
     nop

    /* VR4300 UM §6.3.3. Each closing Count waits for the previous
       LW result. The following opening is a separate timestamp.
       Retain all witnesses in registers across the three reads. */
    .macro wic_read addr,val,hi
    lw      \val,0(\addr)
    xori    \val,\val,1
    mfc0    \hi,$9
    xori    \val,\val,1
    .endm
    mfc0    $t0,$9
accu_wic_tap:
    wic_read $a0,$t1,$t2
    mfc0    $t3,$9
    wic_read $a1,$t4,$t5
    mfc0    $t6,$9
    wic_read $a0,$t7,$t8
.Lquiet:
    ori     $v1,$zero,WIC_QUIET_TAIL
    addu    $v1,$v1,$s7
5:  mfc0    $v0,$9
    nop
    subu    $v0,$v0,$v1
    bltz    $v0,5b
     nop
    sw      $s7,WIC_RELEASE($s0)
    sw      $s4,WIC_RELEASE+4($s0)
    sw      $a2,WIC_IRQ($s0)
    sw      $a3,WIC_IRQ+4($s0)
    ori     $v0,$zero,WIC_DRY
    beq     $s2,$v0,.Lsaved
     nop
    sw      $t0,WIC_TAPS($s0)
    sw      $t1,WIC_TAPS+4($s0)
    sw      $t2,WIC_TAPS+8($s0)
    sw      $t3,WIC_TAPS+12($s0)
    sw      $t4,WIC_TAPS+16($s0)
    sw      $t5,WIC_TAPS+20($s0)
    sw      $t6,WIC_TAPS+24($s0)
    sw      $t7,WIC_TAPS+28($s0)
    sw      $t8,WIC_TAPS+32($s0)
.Lsaved:
    sw      $t9,WIC_STAGE($s0)
.Lfailed:
    sw      $s5,WIC_EDGE($s0)
    sw      $s6,WIC_EDGE+4($s0)
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .org accu_wic_image+WIC_CODE_BYTES
    .set pop
