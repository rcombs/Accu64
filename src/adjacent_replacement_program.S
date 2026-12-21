#include "adjacent_replacement_layout.h"
#include "count_phase_gate.inc"
#include "sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.adjacent_replacement_image,"a",@progbits
    .balign 32
    .globl adr_image, adr_loop, adr_spacer, adr_end

    .macro itags first, lines, dest
    lui     $t0,ADR_CODE >> 16
    ori     $t0,$t0,(ADR_CODE + \first) & 0xffff
    addiu   $t1,$t0,32 * \lines
    addiu   $t2,$a1,\dest
1:  cache   0x04,0($t0)
    addiu   $t0,$t0,32
    addiu   $t2,$t2,4
    mfc0    $t3,$28
    bne     $t0,$t1,1b
     sw     $t3,-4($t2)
    .endm

    .macro dtags dest
    lui     $t0,ADR_DEMAND >> 16
    ori     $t0,$t0,ADR_DEMAND & 0xffff
    addiu   $t1,$a1,\dest
    lw      $t2,ADR_LENGTH($a1)
1:  cache   0x05,0($t0)
    addu    $t0,$t0,$a2
    addiu   $t1,$t1,4
    mfc0    $t3,$28
    addiu   $t2,$t2,-1
    bnez    $t2,1b
     sw     $t3,-4($t1)
    .endm

adr_image:
    sd      $s0,ADR_SAVE($a1)
    sd      $s1,ADR_SAVE+8($a1)
    sd      $s2,ADR_SAVE+16($a1)
    sd      $s3,ADR_SAVE+24($a1)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,ADR_TAG_SAVE($a1)
    sw      $t1,ADR_TAG_SAVE+4($a1)
    lui     $t0,ADR_CODE >> 16
    ori     $t0,$t0,ADR_CODE & 0xffff
    addiu   $t1,$t0,ADR_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    itags   ADR_PAD,ADR_FIRST_I,ADR_IPRE
    itags   ADR_SPACER,ADR_GAP/8,ADR_IPRE+4*ADR_FIRST_I
    dtags   ADR_DPRE
    lui     $t0,0xa470
    lui     $t1,0xa440
    lw      $t2,16($t0)
    lw      $t3,16($t1)
    sw      $t2,ADR_RI($a1)
    sw      $t3,ADR_BEAM($a1)
    sync
    sru_refresh_poll
    move    $s0,$v0
    move    $s1,$t7
    move    $s2,$v1
    lui     $t0,ADR_PRIME >> 16
    ori     $t0,$t0,ADR_PRIME & 0xffff
    lw      $s3,0($t0)
    /* The primer output slot holds the cohort origin until close. */
    lw      $t8,ADR_PRIMED($a1)
    /* A wide BANK bracket allows an earlier launch within the refresh
       aperture. Move that deadline two Count later, retaining the raw
       edge stamps and the selected opening phase. */
    subu    $t1,$s1,$s0
    sltiu   $t1,$t1,31
    sll     $t1,$t1,1
    subu    $t1,$s1,$t1
    addiu   $t1,$t1,2
    mfc0    $t6,$9
1:  subu    $t6,$t6,$t1
    sltiu   $t6,$t6,ADR_EDGE_AGE
    bnez    $t6,1b
     mfc0   $t6,$9
    lw      $v1,ADR_LENGTH($a1)
    lui     $t9,ADR_CODE >> 16
    ori     $t9,$t9,(ADR_CODE + ADR_PAD + 20) & 0xffff
    accu_count_phase_jump $t8

    .org adr_image + ADR_PAD
    .rept 5
    nop
    .endr
    b       .Lopen
     nop

    .org adr_image + ADR_OPEN
.Lopen:
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
    nop
    /* VR4300 §4.6.5: the independent decrement fills the load-delay
       slot. §4.9: a returned load can leave its dirty victim buffered. */
    .org adr_image + ADR_LOOP
adr_loop:
.Lloop:
    lw      $t0,0($a0)
    addiu   $v1,$v1,-1
    bnez    $v1,.Lloop
     addiu  $a0,$a0,16
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
    sync
    mfc0    $v0,$9
    nop
    nop
    mfc0    $v1,$9
    sw      $t3,ADR_STAMP($a1)
    sw      $t4,ADR_STAMP+4($a1)
    sw      $t5,ADR_STAMP+8($a1)
    sw      $t6,ADR_STAMP+12($a1)
    sw      $t7,ADR_STAMP+16($a1)
    sw      $t8,ADR_STAMP+20($a1)
    sw      $v0,ADR_SYNC($a1)
    sw      $v1,ADR_SYNC+4($a1)
    sw      $s0,ADR_EDGE($a1)
    sw      $s1,ADR_EDGE+4($a1)
    sw      $s2,ADR_ANCHORED($a1)
    sw      $s3,ADR_PRIMED($a1)
    sw      $t0,ADR_VALUE($a1)
    sw      $a0,ADR_END($a1)
    itags   ADR_PAD,ADR_FIRST_I,ADR_IPOST
    itags   ADR_SPACER,ADR_GAP/8,ADR_IPOST+4*ADR_FIRST_I
    dtags   ADR_DPOST
    lui     $t0,0xa470
    lui     $t1,0xa440
    lw      $t2,16($t0)
    lw      $t3,16($t1)
    sw      $t2,ADR_RI+4($a1)
    sw      $t3,ADR_BEAM+4($a1)
    lw      $t0,ADR_TAG_SAVE($a1)
    lw      $t1,ADR_TAG_SAVE+4($a1)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,ADR_SAVE($a1)
    ld      $s1,ADR_SAVE+8($a1)
    ld      $s2,ADR_SAVE+16($a1)
    ld      $s3,ADR_SAVE+24($a1)
    jr      $ra
     nop

    .org adr_image + ADR_SPACER
adr_spacer:
    .rept ADR_GAP - 2
    nop
    .endr
    b       .Lloop
     nop
adr_end:
    .set pop
