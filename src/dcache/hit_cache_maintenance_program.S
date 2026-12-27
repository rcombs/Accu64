#include "hit_cache_maintenance_layout.h"

    .set push
    .set noat
    .set noreorder
    .section .rodata.hit_cache_maintenance,"a",@progbits
    .balign 32
    .globl hcm_image,hcm_end,hwi_image,hwi_end,hcm_ops,hcm_text,hcm_alt

    .macro hit_cache_worker image,end,with_halves=0
\image:
    daddiu  $sp,$sp,-96
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,72($sp)
    sw      $t1,76($sp)
    move    $s0,$a0
    lw      $s1,HCM_PLAN_TARGET($a1)
    lw      $s2,HCM_PLAN_RESIDENT($a1)
    lw      $s3,HCM_PLAN_LINES($a1)
    lw      $s4,HCM_PLAN_STRIDE($a1)
    lw      $s5,HCM_PLAN_DIRTY($a1)
    lw      $s6,HCM_PLAN_I($a1)
    lw      $s7,HCM_PLAN_AGE($a1)

    /* The frame and plan are read outside the live-cache window. The
       loop builds and verifies the target tags without any call to C. */
    move    $t0,$s1
    move    $t1,$s2
    move    $t2,$s3
    bnez    $s6,.Lprepare_i\@
     nop
    li      $t3,HCM_DIRTY_WORD
    move    $t8,$s5
.Lprepare_d\@:
    cache   0x01,0($t0)
    beqz    $s2,.Ld_next\@
     andi   $t4,$t8,1
    lw      $t5,0($t1)
    beqz    $t4,.Ld_next\@
     nop
    sw      $t3,0($t1)
.Ld_next\@:
    addiu   $t2,$t2,-1
    srl     $t8,$t8,1
    addu    $t1,$t1,$s4
    bnez    $t2,.Lprepare_d\@
     addu   $t0,$t0,$s4
    b       .Lprepared\@
     nop

.Lprepare_i\@:
    cache   0x00,0($t0)
    beqz    $s2,.Li_next\@
     nop
    cache   0x14,0($t1)
.Li_next\@:
    addiu   $t2,$t2,-1
    addu    $t1,$t1,$s4
    bnez    $t2,.Lprepare_i\@
     addu   $t0,$t0,$s4
.Lprepared\@:
    bal     .Ltags\@
     addiu  $t6,$s0,HCM_PRE

    li      $t0,HCM_CODE
    addiu   $t1,$t0,\end-\image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    addiu   $t0,$s3,-1
    addiu   $t1,$s6,4
    sllv    $t0,$t0,$t1
    addu    $a2,$s1,$t0
    lui     $a1,0x2000
    or      $a1,$a1,$a2
    move    $a0,$s1
    lui     $a3,0xa470
    addiu   $a3,$a3,16
    lui     $t6,1

    mfc0    $t0,$9
    lw      $t1,0($a3)
    addiu   $t7,$t0,20000
.Ledge\@:
    mfc0    $t4,$9
    lw      $t3,0($a3)
    mfc0    $t2,$9
    xor     $t5,$t1,$t3
    and     $t5,$t5,$t3
    and     $t5,$t5,$t6
    bnez    $t5,.Lgate\@
     subu   $t5,$t2,$t7
    move    $t0,$t4
    bltz    $t5,.Ledge\@
     move   $t1,$t3
    /* A model without a BANK edge still produces an unanchored trace. */
    move    $t3,$zero
.Lgate\@:
    addu    $t4,$t2,$s7
2:  mfc0    $t5,$9
    subu    $t5,$t5,$t4
    bltz    $t5,2b
     nop
    b       .Lopen\@
     move   $t7,$s3

    .if \with_halves
    .org \image+HCM_SLOT-16
.Lopen\@:
    mfc0    $s2,$9
    nop
    nop
    .else
    .org \image+HCM_SLOT-4
.Lopen\@:
    .endif
    mfc0    $t5,$9
.Lslot\@:
    nop                           /* Patched with the selected CACHE or NOP. */
    addiu   $t7,$t7,-1
    bnez    $t7,.Lslot\@
     addu   $a0,$a0,$s4
    mfc0    $t8,$9
    sync
    .if \with_halves
    nop                           /* Three clocks from issue to pre-read. */
    .endif
    mfc0    $t9,$9
    lw      $v0,0($a1)
    or      $v0,$v0,$zero
    mfc0    $v1,$9
    .if \with_halves
    nop
    nop
    mfc0    $s5,$9
    .endif
    lw      $t6,0($a3)

    sw      $t0,HCM_EDGE+0($s0)
    sw      $t2,HCM_EDGE+4($s0)
    sw      $t3,HCM_EDGE+8($s0)
    sw      $t1,HCM_PRIOR_RI($s0)
    sw      $t6,HCM_FINAL_RI($s0)
    sw      $t4,HCM_GATE($s0)
    sw      $t5,HCM_OPEN($s0)
    sw      $t8,HCM_ISSUE($s0)
    sw      $t9,HCM_SYNC($s0)
    sw      $v1,HCM_ORDERED($s0)
    sw      $v0,HCM_VALUE($s0)
    .if \with_halves
    /* HWI1 is D-cache only. Use the two unused successor stamps. */
    sw      $s2,HCM_OPEN_PREV($s0)
    sw      $s5,HCM_ORDERED_NEXT($s0)
    .endif
    bal     .Ltags\@
     addiu  $t6,$s0,HCM_POST

    bnez    $s6,.Lsuccessor\@
     nop
    /* These are scratch lines. Discard any unpublished dirty sham or
       mismatched victim before the caller can evict it with its stack. */
    mtc0    $zero,$28
    mtc0    $zero,$29
    move    $t0,$s1
    move    $t1,$s3
3:  cache   0x09,0($t0)
    addiu   $t1,$t1,-1
    bnez    $t1,3b
     addu   $t0,$t0,$s4
    b       .Lreturn\@
     nop

.Lsuccessor\@:
    /* Order the tag-record stores and prime the same backing page in
       both arms before opening the independent fetch bracket. */
    lw      $t0,0($a1)
    or      $t0,$t0,$zero
    mfc0    $t7,$9
    jalr    $a2
     nop
    mfc0    $t8,$9
    cache   0x04,0($a2)
    nop
    nop
    nop
    mfc0    $t9,$28
    sw      $t7,HCM_NEXT_LO($s0)
    sw      $t8,HCM_NEXT_HI($s0)
    sw      $v0,HCM_NEXT_VALUE($s0)
    sw      $t9,HCM_NEXT_TAG($s0)
.Lreturn\@:
    lw      $t0,72($sp)
    lw      $t1,76($sp)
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
    ld      $s7,64($sp)
    jr      $ra
     daddiu $sp,$sp,96

.Ltags\@:
    move    $t0,$s1
    move    $t1,$s3
4:  bnez    $s6,5f
     nop
    b       6f
     cache  0x05,0($t0)
5:  cache   0x04,0($t0)
6:  nop
    nop
    nop
    mfc0    $t2,$28
    sw      $t2,0($t6)
    addiu   $t6,$t6,4
    addiu   $t1,$t1,-1
    bnez    $t1,4b
     addu   $t0,$t0,$s4
    jr      $ra
     nop
    .balign 32
\end:
    .endm

    hit_cache_worker hcm_image,hcm_end
    hit_cache_worker hwi_image,hwi_end,1

hcm_ops:
    nop
    cache   0x19,0($a0)
    cache   0x10,0($a0)
    /* VR4300 User's Manual ch. 16, CACHE (op4..2 = 5, D-cache). */
    cache   0x15,0($a0)

    .balign 32
hcm_text:
    .rept HCM_I_LINES
    jr      $ra
     ori    $v0,$zero,HCM_MARKER
    .space  24
    .endr
hcm_alt:
    .rept HCM_I_LINES
    jr      $ra
     ori    $v0,$zero,HCM_MARKER+1
    .space  24
    .endr
    .set pop
