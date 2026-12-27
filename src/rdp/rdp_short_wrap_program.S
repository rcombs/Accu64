#include "rdp_short_wrap_layout.h"

    .section .rodata.rdp_short_wrap,"a",@progbits
    .set noreorder
    .set nomacro
    .balign 32
    .macro swd_launch name, size, gated=0
\name:
    /* a0=launch ledger, a1=unread/quiet bits, a2=installed image. Prime
       the caller and observers before entering the physical beam gate. */
    move    $t0,$a2
    addiu   $t1,$a2,\size
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    lui     $a2,0xa440
    lui     $a3,0xa410
    lui     $t8,0xa430
    lui     $t9,0xa404
    mfc0    $t7,$9
    ori     $t6,$zero,SWD_BEAM-2
    .balign 32
2:  lw      $t0,16($a2)
    mfc0    $t1,$9
    andi    $t0,$t0,0x3fe
    beq     $t0,$t6,3f
     subu   $t1,$t1,$t7
    srl     $t1,$t1,21
    beqz    $t1,2b
     nop
    b       9f
     nop
3:  ori     $t6,$zero,SWD_BEAM
    .balign 32
4:  mfc0    $t0,$9
    lw      $t2,16($a2)
    mfc0    $t1,$9
    andi    $t2,$t2,0x3fe
    beq     $t2,$t6,5f
     subu   $t2,$t1,$t7
    srl     $t2,$t2,21
    beqz    $t2,4b
     nop
    b       9f
     nop
5:  lw      $t8,8($t8)
    lui     $t2,%hi(SWD_COMMANDS)
    addiu   $t2,$t2,%lo(SWD_COMMANDS)
    andi    $t5,$a1,1
    beqz    $t5,6f
     nop
    sw      $t2,0($a3)
6:  mfc0    $t2,$9
    subu    $t2,$t2,$t1
    sltiu   $t2,$t2,96
    bnez    $t2,6b
     nop
    move    $t3,$zero
    andi    $t2,$a1,1
    beqz    $t2,7f
     move   $t4,$zero
    lui     $t2,%hi(SWD_END)
    addiu   $t2,$t2,%lo(SWD_END)
    mfc0    $t3,$9
    sw      $t2,4($a3)
    mfc0    $t4,$9
7:  sw      $t0,SWD_LAUNCH_EDGE($a0)
    sw      $t1,SWD_LAUNCH_EDGE+4($a0)
    sw      $t3,SWD_LAUNCH_OFFER($a0)
    sw      $t4,SWD_LAUNCH_OFFER+4($a0)
    sw      $t8,SWD_LAUNCH_MI($a0)
8:  mfc0    $t2,$9
    subu    $t2,$t2,$t1
    sltiu   $t2,$t2,240
    bnez    $t2,8b
     nop
    lw      $t5,16($a2)
    .if \gated
    move    $t2,$s1
    .else
    ori     $t2,$zero,5
    .endif
    mfc0    $t6,$9
    sw      $t2,16($t9)
    sync
    mfc0    $t7,$9
    sw      $t6,SWD_LAUNCH_RELEASE($a0)
    sw      $t7,SWD_LAUNCH_RELEASE+4($a0)
    sw      $t5,SWD_LAUNCH_BEAM($a0)
    .if \gated
    b       .Lswr_observe
     nop
    .else
    andi    $t0,$a1,2
    bnez    $t0,9f
     addiu  $a0,$a0,SWD_LAUNCH_MARKERS
    addiu   $a1,$a0,16
    ori     $t2,$zero,0x80
    move    $t3,$t6
    /* Use the same observation for consecutive markers already visible
       in its reply. Preserve their actual shared aperture. */
1:  mfc0    $t0,$9
    lw      $t4,16($t9)
    mfc0    $t1,$9
2:  and     $t5,$t4,$t2
    beqz    $t5,3f
     nop
    sw      $t4,0($a0)
    sw      $t3,0($a1)
    sw      $t1,4($a1)
    addiu   $a0,$a0,4
    addiu   $a1,$a1,8
    sll     $t2,$t2,1
    sltiu   $t5,$t2,0x800
    bnez    $t5,2b
     nop
    b       9f
     nop
3:  subu    $t5,$t1,$t7
    sltiu   $t5,$t5,8192
    bnez    $t5,1b
     move   $t3,$t0
    .endif
9:
    .if \gated
    b       .Lswr_return
     nop
    .else
    jr      $ra
     nop
    .endif
    .endm

    .macro swd_read name
    .balign 32
\name:
    /* a0=sample output, a1=absolute programmed cut. Read the
       complete observation into registers before publishing it. */
    lui     $t0,0xa404
    lui     $t1,0xa410
    lui     $a2,0xa430
1:  mfc0    $t2,$9
    subu    $t2,$t2,$a1
    bltz    $t2,1b
     nop
    mfc0    $v0,$9
    lw      $t2,16($t0)
    lw      $t3,12($t1)
    lw      $t4,8($t1)
    lw      $t5,8($a2)
    lw      $t6,4($t0)
    lw      $t7,0($t0)
    lw      $t8,4($t0)
    lw      $t9,8($t0)
    lw      $a1,16($t0)
    lui     $a2,0xa440
    lw      $a2,16($a2)
    mfc0    $v1,$9
    sw      $v0,0($a0)
    sw      $v1,4($a0)
    sw      $t2,8($a0)
    sw      $t3,12($a0)
    sw      $t4,16($a0)
    sw      $t5,20($a0)
    sw      $t6,24($a0)
    sw      $t7,28($a0)
    sw      $t8,32($a0)
    sw      $t9,36($a0)
    sw      $a1,40($a0)
    jr      $ra
     sw     $a2,44($a0)
    .endm

    .globl swd_image, swd_sample
    swd_launch swd_image, SWD_CODE_BYTES
    swd_read swd_sample
    .org swd_image+SWD_CODE_BYTES

#include "rdp_wrap_overlap_program.inc"
