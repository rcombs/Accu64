#include "dcache_dense_word_layout.h"

    .set push
    .set noreorder
    .section .rodata.accu64.after_scopes.final.108.dense_word,"a",@progbits
    .balign 32
    .globl dws_image, dws_loop
dws_image:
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
    bnez    $t0,.Lsize
     nop
    addiu   $s4,$zero,DWS_CACHE_BYTES
.Lsize:
    lui     $s5,0xa440
    bal     1f
     nop
1:  addiu   $t0,$ra,dws_image-1b
    addiu   $t1,$t0,DWS_IMAGE_BYTES
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop
    sync

    /* Every index touched by the first traversal starts with a dirty
       victim. VR4300 manual §12.5.3 describes the write-allocate miss
       and the old line's separate writeback. */
    move    $t0,$s1
    addu    $t1,$s1,$s4
    li      $t3,0x6f51a2d3
.Lprepare:
    sw      $t3,12($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,.Lprepare
     nop
    sync
    move    $a0,$s1
    bal     .Ltags
     move   $a1,$s4
    sw      $v0,DWS_PRE_ERRORS($s2)
    sw      $v1,DWS_PRE_FIRST($s2)
    sw      $t3,DWS_PRE_LAST($s2)
    lui     $t0,0x2000
    addu    $t0,$s0,$t0
    lw      $t1,4($t0)
    sw      $t1,DWS_PRIME($s2)
    lw      $a3,DWS_WITNESS($s2)

    /* Bracket the public beam transition before the Count-only gate.
       The Default case can take the next eligible steady scanline. */
    lw      $t7,16($s5)
    mfc0    $t6,$9
    move    $t5,$t6
    lui     $t4,0x0010
    addu    $t4,$t4,$t6
.Lbeam:
    mfc0    $t0,$9
    lw      $t1,16($s5)
    mfc0    $t2,$9
    sltiu   $t3,$t1,DWS_MIN_BEAM
    bnez    $t3,.Lnext
     sltiu  $t3,$t1,DWS_MAX_BEAM+1
    beqz    $t3,.Lnext
     addiu  $t3,$t7,2
    bne     $t3,$t1,.Lnext
     nop
    beqz    $s7,.Ledge
     nop
    beq     $t1,$s7,.Ledge
     nop
.Lnext:
    subu    $t3,$t2,$t4
    bgez    $t3,.Lfailure
     move   $t7,$t1
    b       .Lbeam
     move   $t5,$t0
.Ledge:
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
.Lgate:
    mfc0    $t0,$9
    subu    $t1,$t0,$t5
    bltz    $t1,.Lgate
     nop
    mfc0    $t0,$9
dws_loop:
    sw      $a2,0($a0)
    sw      $a2,4($a0)
    sw      $a2,8($a0)
    sw      $a2,12($a0)
    sw      $a2,16($a0)
    sw      $a2,20($a0)
    sw      $a2,24($a0)
    sw      $a2,28($a0)
    addiu   $a0,$a0,32
    bne     $a0,$a1,dws_loop
     nop
    mfc0    $t1,$9
    sync
    mfc0    $t2,$9
    mfc0    $t3,$9
    lw      $t4,16($s5)
    mfc0    $t5,$9
    lw      $t6,0($a3)
    mfc0    $t7,$9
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
    bal     .Ltags
     move   $a1,$s4
    sw      $v0,DWS_POST_ERRORS($s2)
    sw      $v1,DWS_POST_FIRST($s2)
    sw      $t3,DWS_POST_LAST($s2)
    b       .Lreturn
     move   $v0,$zero
.Lfailure:
    addiu   $v0,$zero,1
.Lreturn:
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
.Ltags:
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
    .org dws_image + DWS_IMAGE_BYTES
    .set pop
