#include "vi_off_victim_banks_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.vi_off_victim_banks,"a",@progbits
    .balign 32
    .globl vsb_runner, vsb_end, vsb_enter, vsb_split, vsb_first, vsb_last, vsb_ifill, vsb_done
    .globl vsb_store0, vsb_store1, vsb_store2, vsb_store3, vsb_store4
    .globl vsb_gap0, vsb_gap1, vsb_gap2, vsb_gap3

vsb_runner:
    /* a0 uncached trace, a1 cached alias, a2 dirty, a3 forced I refill. */
    daddiu  $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,64($sp)
    sw      $t1,68($sp)
    move    $s0,$a0
    li      $s1,0xa4700010
    li      $s2,VSB_TARGET
    move    $s3,$a1
    move    $s4,$a3
    li      $s5,VSB_WORD
    li      $s6,VSB_TARGET | 0x20000000

    /* Each condition prepares all five congruent victim indices.
       The timed body holds its data, setup and stamps in registers. */
    move    $t0,$s3
    addiu   $t1,$t0,16*VSB_LINES
    li      $t2,VSB_DIRTY_WORD
1:  cache   0x01,0($t0)
    lw      $t3,0($t0)
    beqz    $a2,2f
     or     $t3,$t3,$zero
    sw      $t2,0($t0)
    sw      $t2,4($t0)
    sw      $t2,8($t0)
    sw      $t2,12($t0)
2:  addiu   $t0,$t0,16
    bne     $t0,$t1,1b
     nop

    .macro vsb_tags output
    move    $t0,$s3
    addiu   $t1,$t0,16*VSB_LINES
    addiu   $t2,$s0,\output
3:  cache   0x05,0($t0)
    addiu   $t0,$t0,16
    addiu   $t2,$t2,4
    nop
    mfc0    $t3,$28
    bne     $t0,$t1,3b
     sw     $t3,-4($t2)
    .endm
    vsb_tags VSB_PRE_TAGS

    li      $t0,VSB_CODE
    addiu   $t1,$t0,vsb_end-vsb_runner
4:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,4b
     nop
    beqz    $s4,5f
     nop
    li      $t0,VSB_CODE
    addiu   $t0,$t0,vsb_ifill-vsb_runner
    cache   0x10,0($t0)
5:  lui     $t6,1
    mfc0    $t0,$9
    lw      $t1,0($s1)
    addiu   $t7,$t0,16000
    bal     .Lvsb_edge
     move   $a3,$zero
    beqz    $v0,.Lvsb_no_edge
     nop
    sw      $t0,VSB_FALL+0($s0)
    sw      $t2,VSB_FALL+4($s0)
    sw      $t3,VSB_FALL+8($s0)
    move    $t0,$t4
    move    $t1,$t3
    bal     .Lvsb_edge
     move   $a3,$t6
    bnez    $v0,.Lvsb_gate
     nop
.Lvsb_no_edge:
    move    $t0,$zero
    move    $t1,$zero
    move    $t3,$zero
    mfc0    $t2,$9
.Lvsb_gate:
    addiu   $a0,$t2,VSB_LEAD
6:  mfc0    $t4,$9
    subu    $t4,$t4,$a0
    bltz    $t4,6b
     nop
vsb_enter:
    b       .Lvsb_stores
     nop

    /* VR4300 UM §§4.9 and 11.3.2. An allocating SW can return
       with the displaced 16-byte line still buffered for writeback. */
    .macro vsb_tail_words offset
    sw      $s5,(\offset+4)($s2)
    sw      $s5,(\offset+8)($s2)
    sw      $s5,(\offset+12)($s2)
    .endm
    .macro vsb_pad gap,next
\gap:
    b       \next
     nop
    .space 4*VSB_PAD,0
    .endm

    .balign 32
.Lvsb_stores:
    mfc0    $t4,$9
vsb_first:
    sw      $s5,0($s2)
    mfc0    $t5,$9
    move    $t6,$t4
    move    $t7,$t5
vsb_store0:
    vsb_tail_words 0
    vsb_pad vsb_gap0,.Lvsb_second
.Lvsb_second:
    sw      $s5,16($s2)
vsb_store1:
    vsb_tail_words 16
    vsb_pad vsb_gap1,vsb_ifill
    .balign 32
vsb_ifill:
    sw      $s5,32($s2)
vsb_store2:
    vsb_tail_words 32
    vsb_pad vsb_gap2,.Lvsb_fourth
.Lvsb_fourth:
    sw      $s5,48($s2)
vsb_store3:
    vsb_tail_words 48
    vsb_pad vsb_gap3,.Lvsb_fifth
.Lvsb_fifth:
    mfc0    $t6,$9
vsb_last:
    sw      $s5,64($s2)
    mfc0    $t7,$9
vsb_store4:
    vsb_tail_words 64
    b       vsb_done
     nop

    /* Two eight-word groups, starting at byte 12 and byte 44. The
       first and last allocators have separate return stamps. */
    .balign 32
vsb_split:
    mfc0    $t4,$9
    sw      $s5,12($s2)
    mfc0    $t5,$9
    .set vsb_offset,16
    .rept 7
    sw      $s5,vsb_offset($s2)
    .set vsb_offset,vsb_offset+4
    .endr
    .rept 5
    sw      $s5,vsb_offset($s2)
    .set vsb_offset,vsb_offset+4
    .endr
    mfc0    $t6,$9
    sw      $s5,64($s2)
    mfc0    $t7,$9
    sw      $s5,68($s2)
    sw      $s5,72($s2)
    b       vsb_done
     nop

vsb_done:
    mfc0    $t8,$9
    lw      $a1,80($s6)
    or      $a1,$a1,$zero
    mfc0    $t9,$9
    lw      $a2,0($s1)
    mfc0    $a3,$9
    sw      $t0,VSB_RISE+0($s0)
    sw      $t2,VSB_RISE+4($s0)
    sw      $t3,VSB_RISE+8($s0)
    sw      $t1,VSB_PREV_RI($s0)
    sw      $a0,VSB_GATE($s0)
    sw      $t4,VSB_OPEN($s0)
    sw      $t5,VSB_FIRST($s0)
    sw      $t6,VSB_LAST_OPEN($s0)
    sw      $t7,VSB_LAST($s0)
    sw      $t8,VSB_ISSUE($s0)
    sw      $t9,VSB_ORDERED($s0)
    sw      $a1,VSB_WITNESS($s0)
    sw      $a2,VSB_AFTER_RI($s0)
    sw      $a3,VSB_AFTER_COUNT($s0)
    sw      $v0,VSB_ANCHORED($s0)
    vsb_tags VSB_POST_TAGS

    lui     $t0,0x2000
    or      $t0,$s3,$t0
    lw      $t1,0($t0)
    lw      $t2,64($t0)
    sw      $t1,VSB_VICTIM0($s0)
    sw      $t2,VSB_VICTIM4($s0)
    move    $t0,$s3
    addiu   $t1,$t0,16*VSB_LINES
7:  cache   0x01,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,7b
     nop
    lw      $t0,80($s6)
    lw      $t0,64($sp)
    lw      $t1,68($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    jr      $ra
     daddiu $sp,$sp,80

    vsc_bank_edge .Lvsb_edge
    .balign 32
vsb_end:
    .set pop
