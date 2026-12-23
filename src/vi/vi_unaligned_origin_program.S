#include "vi_unaligned_origin_layout.h"

/* a0: installed code, a1: clock record. Keep all witnesses in registers
 * across the active line. VR4300 User's Manual §6.3.3 defines CP0 Count. */
.section .rodata.vi_unaligned_origin_image,"a",@progbits
.balign 32
.set noreorder
.globl vuo_clock_image
vuo_clock_image:
    addiu   $t0,$a0,VUO_CODE_BYTES
1:
    cache   0x14,0($a0)
    addiu   $a0,$a0,32
    bne     $a0,$t0,1b
     nop
    sync
    lui     $t0,0xa440
    lui     $t1,0x001c
    mfc0    $t2,$9

/* RCP Documentation rev. 6, Video Interface registers. Wait in a
 * known preceding halfline and retain the last negative/open and first
 * positive/close Count stamps. Both edges lie outside the active line. */
    .macro vuo_edge target, lo, hi
    ori     $t8,$zero,\target-2
1:
    mfc0    $t3,$9
    lw      $t4,16($t0)
    subu    $t5,$t3,$t2
    sltu    $t5,$t5,$t1
    beqz    $t5,.Lfailed
     andi   $t4,$t4,0x3fe
    bne     $t4,$t8,1b
     nop
2:
    move    \lo,$t3
    mfc0    $t3,$9
    lw      $t4,16($t0)
    mfc0    \hi,$9
    subu    $t5,\hi,$t2
    sltu    $t5,$t5,$t1
    beqz    $t5,.Lfailed
     andi   $t4,$t4,0x3fe
    beq     $t4,$t8,2b
     nop
    addiu   $t4,$t4,-\target
    bnez    $t4,.Lfailed
     nop
    .endm
    vuo_edge VUO_FIRST,$a2,$a3

/* With 2979.17 Count per progressive line, the quiet runway from
 * CURRENT 32 crosses V [37,39) and returns near CURRENT 44. */
3:
    mfc0    $t3,$9
    subu    $t5,$t3,$a3
    sltiu   $t5,$t5,VUO_QUIET_COUNT
    bnez    $t5,3b
     nop
    lw      $v1,16($t0)
    mfc0    $a0,$9
    vuo_edge VUO_LAST,$t6,$t7

    sw      $a2,0($a1)
    sw      $a3,4($a1)
    sw      $t6,8($a1)
    sw      $t7,12($a1)
    sw      $t2,16($a1)
    sw      $a0,20($a1)
    sw      $v1,24($a1)
    jr      $ra
     ori    $v0,$zero,1
.Lfailed:
    jr      $ra
     move   $v0,$zero
    .space VUO_CODE_BYTES-(.-vuo_clock_image)
