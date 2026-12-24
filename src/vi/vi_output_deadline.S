/* How much earlier does a pixel commit close than an H_VIDEO extension?
 * See vi_output_deadline.inc. One warmed SW site for all 17 offers.
 * No stack, timing table or sample traffic near a deadline. */
#include "vi_contended_line_layout.h"
    .section .rodata.vo_deadline,"a",@progbits
    .set push
    .set noreorder
    .balign 32
    .globl vo_deadline_image
vo_deadline_image:
    /* a0 output, a1 gate, a2 signed end step, a3 tag << 8 | slot */
    li      $t0,VLC_CODE
    addiu   $t1,$t0,.Lend-vo_deadline_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    lui     $t0,0xa440
    lw      $t1,36($t0)         /* first H_VIDEO */
    ori     $t2,$zero,748
    lui     $t3,0xffff
    and     $t3,$t3,$t1
    or      $t2,$t3,$t2         /* extended H_VIDEO */
    addiu   $t3,$t0,36          /* first 16 stores go here */
    li      $t4,16
    mfc0    $t5,$9
    move    $t6,$t5
    lui     $t7,16
2:  mfc0    $t8,$9
    lw      $t9,16($t0)
    mfc0    $v0,$9
    andi    $t9,$t9,1022
    addiu   $v1,$t9,-40
    bnez    $v1,3f
     subu   $v1,$v0,$t5
    move    $t6,$t8
3:  addiu   $t9,$t9,-42
    beqz    $t9,4f
     sltu   $v1,$v1,$t7
    bnez    $v1,2b
     nop
    b       .Ltimeout
     nop

    /* Stage all but the commit before the first gate. Keep address
     * selection fixed until vertical blank. */
4:  addu    $a1,$a1,$v0
    sw      $t6,0($a0)
    sw      $v0,4($a0)
    andi    $t9,$a3,255
    srl     $a3,$a3,8
    li      $t8,0xf7bdf7bd
    sw      $t9,56($t0)
    sw      $t8,60($t0)
    addiu   $t9,$t9,1
    sw      $t9,56($t0)
    sw      $t8,60($t0)
    addiu   $t9,$t9,1
    li      $t8,255
    sw      $t9,56($t0)
    sw      $t8,60($t0)
    addiu   $t9,$t9,1
    sw      $t9,56($t0)
    sync
    addiu   $a0,$a0,8
    move    $t5,$v0

    /* VR4300 §6.3.3. Six nominal NTSC lines per gate. Keep advancing
     * from one epoch to avoid accumulating polling delays. */
    /* Five issue slots per iteration, including the explicit CP0
     * load gap. Timestamp the offer one iteration after the final
     * sample, thus 5..9 CPU cycles after Count first reaches a1. */
.Lgate:
    mfc0    $t6,$9
     nop
    subu    $t6,$t6,$a1
    bltz    $t6,.Lgate
     nop
    mfc0    $t6,$9
    sw      $t2,0($t3)
    sync
    lw      $t7,0($t0)
    mfc0    $t8,$9
    lw      $t9,16($t0)
    lw      $v0,36($t0)
    sw      $t6,0($a0)
    sw      $t8,4($a0)
    sw      $t9,8($a0)
    sw      $v0,12($a0)
    beqz    $t4,.Lblank
     addiu  $a0,$a0,16

    /* Prepare the next end in the following line, well past E=748.
     * The last probe keeps the long window for the data commit. */
    addiu   $t4,$t4,-1
    addiu   $t8,$a1,1800
    addiu   $a1,$a1,17875
    bnez    $t4,5f
     addu   $t1,$t1,$a2
    /* The gap after the last reference has five available rows.
     * Give rows 94..97 ends 430 + 8*digit, then restore 748 on
     * row 98. Even a 500 ppm phase slip over 96 lines leaves these
     * stores before the shortest end. No port accesses here. */
    li      $t4,4
    lui     $t6,0xffff
    and     $t1,$t1,$t6
.Ltag:
    andi    $t6,$a3,31
    sll     $t6,$t6,3
    addiu   $t6,$t6,430
    or      $t6,$t6,$t1
    bnez    $t4,.Lwait_tag
     srl    $a3,$a3,5
    move    $t6,$t2
.Lwait_tag:
    mfc0    $t9,$9
    subu    $t9,$t9,$t8
    bltz    $t9,.Lwait_tag
     nop
    sw      $t6,36($t0)
    sync
    lw      $t9,36($t0)
    bne     $t9,$t6,.Ltimeout
     addiu  $t8,$t8,2979
    bgtz    $t4,.Ltag
     addiu  $t4,$t4,-1
    move    $t4,$zero
    addiu   $t3,$t0,60
    b       .Lgate
     move   $t2,$zero
5:  mfc0    $t6,$9
    subu    $t6,$t6,$t8
    bltz    $t6,5b
     nop
    sw      $t1,36($t0)
    sync
    lw      $t8,36($t0)
    bne     $t8,$t1,.Ltimeout
     nop
    b       .Lgate
     nop

.Lblank:
    lw      $t9,16($t0)
    mfc0    $t8,$9
    subu    $t8,$t8,$t5
    lui     $t6,8
    sltu    $t8,$t8,$t6
    beqz    $t8,.Ltimeout
     andi   $t9,$t9,1022
    sltiu   $t8,$t9,256
    bnez    $t8,.Lblank
     nop
    sw      $t9,0($a0)
    jr      $ra
     move   $v0,$t7
.Ltimeout:
    jr      $ra
     move   $v0,$zero
    .balign 32
.Lend:
    .space VLC_CODE_BYTES-(.-vo_deadline_image)
    .set pop
