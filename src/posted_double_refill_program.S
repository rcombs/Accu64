#include "posted_double_refill_layout.h"
#include "count_phase_gate.inc"
#include "sru_refresh_poll.inc"

    .section .rodata.posted_double_refill,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl pdf_runner, pdf_runner_end, pdf_store_slots, pdf_posted_pair
    .globl pdf_first, pdf_final, pdf_destination_count

    .macro pdf_tag kind, address, offset
    li      $t9,\address
    cache   \kind,0($t9)
    nop
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,\offset($s0)
    .endm

    .macro pdf_tags offset
    pdf_tag 0x04, PDF_FIRST,    \offset
    pdf_tag 0x04, PDF_FIRST+32, \offset+4
    pdf_tag 0x04, PDF_FINAL,    \offset+8
    pdf_tag 0x05, PDF_DEMAND,   \offset+12
    .endm

pdf_runner:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,48($sp)
    sw      $t1,52($sp)
    move    $s0,$a0
    move    $s1,$a1
    move    $s2,$a2
    lw      $s3,PDF_ORIGIN($s0)
    move    $s4,$sp
    move    $s5,$a3

    li      $t9,PDF_CODE
    addiu   $t1,$t9,pdf_runner_end-pdf_runner
1:  cache   0x14,0($t9)
    addiu   $t9,$t9,32
    bne     $t9,$t1,1b
     nop

    li      $t9,PDF_DEMAND
    andi    $t0,$s1,PDF_VICTIM_DIRTY
    beqz    $t0,2f
     nop
    li      $t9,PDF_VICTIM
    lw      $t0,0($t9)
    li      $t0,PDF_DIRTY
    b       3f
     sw     $t0,0($t9)
2:  lw      $t0,0($t9)
3:  sync
    li      $t9,PDF_FIRST
    cache   0x14,0($t9)
    cache   0x14,32($t9)
    andi    $t0,$s1,PDF_PAIR_MASK
    beqz    $t0,5f
     nop
    cache   0x10,0($t9)
    addiu   $t0,$t0,-1
    bnez    $t0,5f
     nop
    cache   0x10,32($t9)
5:  li      $t9,PDF_FINAL
    cache   0x14,0($t9)
    andi    $t0,$s1,PDF_FINAL_COLD
    beqz    $t0,6f
     nop
    cache   0x10,0($t9)
6:  pdf_tags PDF_PRE_TAGS

    /* No refresh writes. The entire measured aperture must remain
       before the next BANK transition in the stopped 2047 geometry. */
    sru_refresh_poll 4096
    sw      $v0,PDF_EDGE($s0)
    sw      $t7,PDF_EDGE+4($s0)
    beqz    $v1,.Lrestore
     addu   $s2,$s2,$t7
    sw      $s2,PDF_GATE($s0)
    sync
    li      $t9,PDF_PRIME_POST
    lw      $k0,0($t9)
    li      $t9,PDF_PRIME_FIRST
    lw      $k1,0($t9)
    li      $t9,PDF_PRIME_FINAL
    lw      $v0,0($t9)

    li      $a1,PDF_SINK|0x20000000
    li      $t8,PDF_STORED
    li      $a2,PDF_DEMAND
    move    $a3,$s5
7:  mfc0    $t0,$9
    subu    $t0,$t0,$s2
    bltz    $t0,7b
     nop
    li      $t9,PDF_CODE
    addiu   $t9,$t9,.Lpad-pdf_runner+20
    accu_count_phase_jump $s3
.Lpad:
    .space 20,0
    b       .Lopen
     move   $sp,$a2

    .balign 32
.Lopen:
    /* Half-rate Count and sequential line replacement, VR4300
       UM §§6.3.3, 11.3.3. The two adjacent SW slots issue distinct
       single-write requests (§12.6.3). Leave the live window free
       of fences, polling and output stores. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
pdf_store_slots:
    nop
    nop
    or      $t9,$zero,$zero
    nop
    nop
    .word   0x08000000 | (((PDF_FIRST+24) >> 2) & 0x03ffffff)
     addiu  $t9,$t9,1

    .balign 32
.Lfinish:
    move    $sp,$s4
    sw      $t0,PDF_COUNTS($s0)
    sw      $t1,PDF_COUNTS+4($s0)
    sw      $t2,PDF_COUNTS+8($s0)
    sw      $t5,PDF_COUNTS+12($s0)
    sw      $t6,PDF_COUNTS+16($s0)
    sw      $t7,PDF_COUNTS+20($s0)
    sw      $t4,PDF_SLOT($s0)
    sw      $t9,PDF_MARKER($s0)
    sw      $k0,PDF_PRIMES($s0)
    sw      $k1,PDF_PRIMES+4($s0)
    sw      $v0,PDF_PRIMES+8($s0)
    lui     $t1,0xa470
    lw      $t0,16($t1)
    sw      $t0,PDF_RI_CLOSE($s0)
    pdf_tags PDF_POST_TAGS
    li      $t9,PDF_DEMAND|0x20000000
    lw      $t0,0($t9)
    sw      $t0,PDF_BACKING($s0)
    li      $t9,PDF_VICTIM|0x20000000
    lw      $t0,0($t9)
    sw      $t0,PDF_BACKING+4($s0)
    li      $t9,PDF_DEMAND
    cache   0x15,0($t9)
    sync
    ori     $t0,$zero,1
    sw      $t0,PDF_DONE($s0)
.Lrestore:
    lw      $t0,48($sp)
    lw      $t1,52($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    jr      $ra
     addiu  $sp,$sp,64

    .balign 32
pdf_runner_end:

pdf_first:
    .org pdf_first+24
    addiu   $t9,$t9,2
    sw      $t8,0($sp)
    .word   0x08000000 | ((PDF_FINAL >> 2) & 0x03ffffff)
     mfc0   $t3,$9
    .org pdf_first+64

pdf_final:
    addiu   $t9,$t9,4
pdf_destination_count:
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    move    $t4,$t3
    .word   0x08000000 | (((PDF_CODE+.Lfinish-pdf_runner) >> 2) & 0x03ffffff)
     mfc0   $t7,$9

pdf_posted_pair:
    sw      $t8,0($a1)
    sw      $t8,8($a1)
    .set pop
