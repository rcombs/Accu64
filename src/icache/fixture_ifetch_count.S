#include "ifetch_count_layout.h"

    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.3.zz_ifetch_count,"a",@progbits
    .balign 32
    .globl accu_count_publication_image
accu_count_publication_image:
    .org accu_count_publication_image + COUNT_BODY_ENTRY
    nop
    mfc0    $v0,$9
    /* The installer replaces exactly one of slots 0, 1 or 3. */
    nop
    nop
    nop
    nop
    mfc0    $v1,$9
    addu    $t7,$v0,$zero
    jr      $ra
     li     $t9,COUNT_BODY_TAG

    .org accu_count_publication_image + COUNT_RUNNER
    /* a0 = body entry, a1 = deadline, a2 = result, a3 = phase:mode.
       The measured call and return stay within warmed scratch lines. */
    move    $t8,$ra
    addiu   $t9,$a0,-COUNT_BODY_ENTRY
    sll     $t9,$t9,3
    srl     $t9,$t9,3
    lui     $t0,0x8000
    or      $t9,$t9,$t0
    addiu   $t0,$t9,COUNT_RUNNER
    addiu   $t1,$t9,COUNT_IMAGE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    cache   0x14,0($t9)
    cache   0x14,32($t9)
    andi    $t0,$a3,3
    li      $t1,2
    beq     $t0,$t1,.Lcold_next
     nop
    b       .Ltag_before
     nop
.Lcold_next:
    cache   0x00,32($t9)

    .macro tag_pair base, field
    cache   0x04,0(\base)
    nop
    nop
    nop
    mfc0    $t0,$28
    cache   0x04,32(\base)
    nop
    nop
    nop
    mfc0    $t1,$28
    sw      $t0,\field($a2)
    sw      $t1,\field+4($a2)
    .endm
.Ltag_before:
    sync
    tag_pair $t9, COUNT_TAG_BEFORE
    /* Jump into the same padding from either end without relocating any
       sample or changing the loop that selects the Count deadline. */
    srl     $t0,$a3,2
    sll     $t0,$t0,2
    addiu   $a3,$t9,.Lphase-accu_count_publication_image+(COUNT_PHASES-1)*4
    subu    $a3,$a3,$t0
    li      $v0,-1
    li      $t6,-2
2:  mfc0    $t0,$9
    subu    $t0,$t0,$a1
    bltz    $t0,2b
     nop
    jr      $a3
     nop
.Lphase:
    .rept COUNT_PHASES-1
    nop
    .endr
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    jalr    $a0
     nop
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    sw      $t0,COUNT_OUTER+0($a2)
    sw      $t1,COUNT_OUTER+4($a2)
    sw      $t2,COUNT_OUTER+8($a2)
    sw      $t3,COUNT_OUTER+12($a2)
    sw      $t4,COUNT_OUTER+16($a2)
    sw      $t5,COUNT_OUTER+20($a2)
    sw      $v0,COUNT_FIRST($a2)
    sw      $v1,COUNT_SECOND($a2)
    sw      $t6,COUNT_EARLY($a2)
    sw      $t7,COUNT_LATE($a2)
    sw      $t9,COUNT_RETURN_TAG($a2)
    addiu   $a0,$a0,-COUNT_BODY_ENTRY
    tag_pair $a0, COUNT_TAG_AFTER
    jr      $t8
     nop
    .org accu_count_publication_image + COUNT_IMAGE_BYTES
