#include "dcache_dense_word_layout.h"

    .set push
    .set noreorder
    .section .rodata.accu64.after_scopes.final.108.dense_word,"a",@progbits
    .balign 32
    .globl dws_image, dws_loop
    .macro DWS_PROGRAM image, loop, audio=0, spacing=0
\image:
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
    lw      $s3,DWS_LINES($s2)
    lw      $s6,DWS_AGE($s2)
    lw      $s7,DWS_ANCHOR($s2)
    sll     $s3,$s3,4
    move    $s4,$s3
    sltiu   $t0,$s4,DWS_CACHE_BYTES
    bnez    $t0,.Lsize\@
     nop
    addiu   $s4,$zero,DWS_CACHE_BYTES
.Lsize\@:
    lui     $s5,0xa440
    bal     1f
     nop
1:  addiu   $t0,$ra,\image-1b
    addiu   $t1,$t0,DWS_IMAGE_BYTES
.Lwarm\@:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm\@
     nop
    sync

    /* Every index touched by the first traversal starts with a dirty
       victim. VR4300 manual §§4.9 and 11.3.2 describe the write-allocate miss
       and the old line's separate writeback. */
    move    $t0,$s1
    addu    $t1,$s1,$s4
    li      $t3,0x6f51a2d3
.Lprepare\@:
    sw      $t3,12($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,.Lprepare\@
     nop
    sync
    move    $a0,$s1
    bal     .Ltags\@
     move   $a1,$s4
    sw      $v0,DWS_PRE_ERRORS($s2)
    sw      $v1,DWS_PRE_FIRST($s2)
    sw      $t3,DWS_PRE_LAST($s2)
    lui     $t0,0x2000
    addu    $t0,$s0,$t0
    lw      $t1,4($t0)
    sw      $t1,DWS_PRIME($s2)
    lw      $a3,DWS_WITNESS($s2)

    .if \audio
    bal     .Laudiohistory\@
     nop
    bnez    $v0,.Lfailure\@
     nop
    .endif

    /* Bracket the public beam transition before the Count-only gate.
       The Default case can take the next eligible steady scanline. */
    lw      $t7,16($s5)
    mfc0    $t6,$9
    move    $t5,$t6
    lui     $t4,0x0010
    addu    $t4,$t4,$t6
.Lbeam\@:
    mfc0    $t0,$9
    lw      $t1,16($s5)
    mfc0    $t2,$9
    sltiu   $t3,$t1,DWS_MIN_BEAM
    bnez    $t3,.Lnext\@
     sltiu  $t3,$t1,DWS_MAX_BEAM+1
    beqz    $t3,.Lnext\@
     addiu  $t3,$t7,2
    bne     $t3,$t1,.Lnext\@
     nop
    beqz    $s7,.Ledge\@
     nop
    beq     $t1,$s7,.Ledge\@
     nop
.Lnext\@:
    subu    $t3,$t2,$t4
    bgez    $t3,.Lfailure\@
     move   $t7,$t1
    b       .Lbeam\@
     move   $t5,$t0
.Ledge\@:
    addu    $t4,$t2,$s6
    move    $s6,$t5
    move    $t5,$t4
    move    $s7,$t2
    move    $t8,$t7
    move    $t9,$t1
    move    $a0,$s0
    addu    $a1,$s0,$s3
    lui     $a2,0x1357
    ori     $a2,$a2,0x9bdf
    .if \audio
    /* Place the LEN and STATUS samples outside the fixed store window. */
    addiu   $t4,$t5,-64
1:  mfc0    $t0,$9
    subu    $t1,$t0,$t4
    bltz    $t1,1b
     nop
    lui     $v1,0xa450
    mfc0    $s1,$9
    lw      $s0,4($v1)
    lw      $s3,12($v1)
    mfc0    $v0,$9
    .endif
.Lgate\@:
    mfc0    $t0,$9
    subu    $t1,$t0,$t5
    bltz    $t1,.Lgate\@
     nop
    mfc0    $t0,$9
\loop:
    sw      $a2,0($a0)
    sw      $a2,4($a0)
    sw      $a2,8($a0)
    sw      $a2,12($a0)
    .rept \spacing
    nop
    .endr
    sw      $a2,16($a0)
    sw      $a2,20($a0)
    sw      $a2,24($a0)
    sw      $a2,28($a0)
    .rept \spacing
    nop
    .endr
    addiu   $a0,$a0,32
    bne     $a0,$a1,\loop
     nop
    mfc0    $t1,$9
    sync
    mfc0    $t2,$9
    mfc0    $t3,$9
    lw      $t4,16($s5)
    mfc0    $t5,$9
    lw      $t6,0($a3)
    mfc0    $t7,$9
    .if \audio
    /* Keep SYNC, the end-beam stamp and ordered read in their original
       order. Use the ordered read's closing timestamp as the outer bound. */
    lui     $s5,0xa450
    lw      $a0,4($s5)
    lw      $a2,12($s5)
    mfc0    $v1,$9
    sw      $s1,DWA_BEFORE($s2)
    sw      $s0,DWA_BEFORE+4($s2)
    sw      $s3,DWA_BEFORE+8($s2)
    sw      $v0,DWA_BEFORE+12($s2)
    sw      $t7,DWA_AFTER($s2)
    sw      $a0,DWA_AFTER+4($s2)
    sw      $a2,DWA_AFTER+8($s2)
    sw      $v1,DWA_AFTER+12($s2)
    .endif
    sw      $t8,DWS_PREVIOUS($s2)
    sw      $t9,DWS_BEAM($s2)
    sw      $s6,DWS_EDGE_LO($s2)
    sw      $s7,DWS_EDGE_HI($s2)
    sw      $t0,DWS_OPEN($s2)
    sw      $t1,DWS_CLOSE($s2)
    sw      $t2,DWS_SYNC($s2)
    sw      $t3,DWS_END_LO($s2)
    sw      $t4,DWS_END_BEAM($s2)
    sw      $t5,DWS_END_HI($s2)
    sw      $t7,DWS_ORDERED($s2)
    sw      $t6,DWS_WORD($s2)
    subu    $a0,$a1,$s4
    bal     .Ltags\@
     move   $a1,$s4
    sw      $v0,DWS_POST_ERRORS($s2)
    sw      $v1,DWS_POST_FIRST($s2)
    sw      $t3,DWS_POST_LAST($s2)
    b       .Lreturn\@
     move   $v0,$zero
.Lfailure\@:
    addiu   $v0,$zero,1
.Lreturn\@:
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

    /* Check every dirty tag without data accesses that could replace
       one of the 512 lines under observation. */
.Ltags\@:
    mfc0    $t6,$28
    mfc0    $t7,$29
    addu    $t1,$a0,$a1
    move    $v0,$zero
    move    $v1,$zero
    lui     $t4,0x01ff
    ori     $t4,$t4,0xff00
    addiu   $t5,$zero,-64
1:  cache   0x05,0($a0)
    srl     $t2,$a0,4
    and     $t2,$t2,$t4
    mfc0    $t3,$28
    ori     $t2,$t2,0xc0
    bnez    $v1,2f
     and    $t8,$t3,$t5
    move    $v1,$t3
2:  xor     $t8,$t8,$t2
    sltu    $t8,$zero,$t8
    addu    $v0,$v0,$t8
    addiu   $a0,$a0,16
    bne     $a0,$t1,1b
     nop
    mtc0    $t6,$28
    mtc0    $t7,$29
    jr      $ra
     nop
    .if \audio
.Laudiohistory\@:
    /* Observe two preceding public LEN edges, away from the opening.
       At DACRATE 1520, two stereo samples are about 2931 Count
       (see the physical DAC clock control in docs/ai.md). */
    addiu   $t9,$s7,-8
    mfc0    $t6,$9
    lui     $t4,0x0020
    addu    $t6,$t6,$t4
1:  lw      $t0,16($s5)
    andi    $t0,$t0,0x3fe
    beq     $t0,$t9,2f
     mfc0   $t3,$9
    subu    $t3,$t3,$t6
    bltz    $t3,1b
     nop
    jr      $ra
     addiu  $v0,$zero,1
2:  lui     $t0,0xa450
    addiu   $t6,$t3,7200
    addiu   $t8,$s2,DWA_HISTORY
    addiu   $t9,$t8,24
    mfc0    $t5,$9
    lw      $t1,4($t0)
3:  mfc0    $t3,$9
    lw      $t2,4($t0)
    mfc0    $t4,$9
    beq     $t2,$t1,4f
     nop
    sw      $t5,0($t8)
    sw      $t4,4($t8)
    sw      $t2,8($t8)
    move    $t1,$t2
    addiu   $t8,$t8,12
    beq     $t8,$t9,5f
     nop
4:  subu    $t7,$t4,$t6
    bltz    $t7,3b
     move   $t5,$t3
5:  jr      $ra
     move   $v0,$zero
    .endif
    .org \image + DWS_IMAGE_BYTES
    .endm

    DWS_PROGRAM dws_image,dws_loop

    .balign 32
    .globl dwa_image, dwa_loop
    DWS_PROGRAM dwa_image,dwa_loop,1

    .balign 32
    .globl dwo_spaced_image, dwo_spaced_loop
    DWS_PROGRAM dwo_spaced_image,dwo_spaced_loop,0,DWO_SPACING
    .set pop
