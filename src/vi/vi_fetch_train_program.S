#include "vi_fetch_train_layout.h"

/* The traceShift worker polls six VI boundaries and samples the train
 * between CURRENT 160 and 344. Keep the opening and seven-instruction
 * load loop together in a fixed, warmed copy. */
.section .rodata.vi_fetch_train_image,"a",@progbits
.balign 32
.set noreorder
.set noat
.globl vft_image
vft_image:
    /* a0: copied code, a1: clock record, a2: probe, a3: load count. */
    addiu   $t0,$a0,VFT_CODE_BYTES
1:
    cache   0x14,0($a0)
    addiu   $a0,$a0,32
    bne     $a0,$t0,1b
     nop

    move    $t1,$a1
    addiu   $t0,$a1,VFT_CLOCK_BYTES
2:
    sw      $zero,0($t1)
    addiu   $t1,$t1,16
    bne     $t1,$t0,2b
     nop
    sync
    lui     $t0,0xa440
    lui     $t7,0x000f
    mfc0    $t6,$9

    .macro vft_edge target, offset
    addiu   $t1,$zero,\target
    move    $t2,$t6
1:
    mfc0    $t3,$9
    lw      $t4,16($t0)
    andi    $t4,$t4,1022
    mfc0    $t5,$9
    beq     $t4,$t1,2f
     subu   $t4,$t5,$t6
    sltu    $t4,$t4,$t7
    bnez    $t4,1b
     move   $t2,$t3
    b       .Lfailed
     nop
2:
    sw      $t2,\offset($a1)
    sw      $t3,\offset+4($a1)
    sw      $t5,\offset+8($a1)
    .endm

    vft_edge 16, 0
    vft_edge 84, 12
    vft_edge 154, 24
    vft_edge 160, 36

    /* Preserve the archive's opening instructions and probe cadence.
     * A register-only visit branches to the same closing beam polls. */
    sll     $a3,$a3,0
    bltz    $a3,.Lclose
     nop
    beqz    $a3,.Lclose
     move   $t2,$a1
    move    $t3,$zero
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    sw      $t4,VFT_OPEN($a1)
    sw      $t5,VFT_OPEN+4($a1)
.Lread:
    lw      $t4,0($a2)
    xor     $t3,$t3,$t4
    mfc0    $t5,$9
    sw      $t5,VFT_STAMPS($t2)
    addiu   $a3,$a3,-1
    bnez    $a3,.Lread
     addiu  $t2,$t2,4

    sw      $t3,VFT_FOLD($a1)
    sw      $t4,VFT_LAST_VALUE($a1)
    lw      $t4,16($t0)
    sw      $t4,VFT_BEAM($a1)
.Lclose:
    vft_edge 344, 48
    vft_edge 500, 60
    jr      $ra
     ori    $v0,$zero,1
.Lfailed:
    jr      $ra
     move   $v0,$zero
    .purgem vft_edge
    .space VFT_CODE_BYTES-(.-vft_image)
