#include "posted_double_refill_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .section .rodata.posted_double_refill,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl pdf_posted_pair, pdf_first, pdf_distance_first

    .macro pdf_tag kind, address, offset, selected=0
    .if \selected
    move    $t9,$s6
    .else
    li      $t9,\address
    .endif
    cache   \kind,0($t9)
    nop
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,\offset($s0)
    .endm

    .macro pdf_tags offset, turn=0
    pdf_tag 0x04, PDF_FIRST,    \offset
    pdf_tag 0x04, PDF_FIRST+32, \offset+4
    pdf_tag 0x04, PDF_FINAL,    \offset+8, \turn
    pdf_tag 0x05, PDF_DEMAND,   \offset+12
    .endm

    .macro pdf_program name, spacing=0, turn=0, distance=0, entry=0, device=0
    .balign 32
    .globl \name\()_runner, \name\()_runner_end, \name\()_store_slots
    .globl \name\()_final, \name\()_destination_count, \name\()_open
\name\()_runner:
    addiu   $sp,$sp,-(64+16*\device)
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    .if \turn
    sd      $s6,56($sp)
    .endif
    .if \device
    sd      $s7,64($sp)
    .endif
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
    .if \device
    lw      $s6,PDF_DEVICE_FINAL($s0)
    lw      $s7,PDF_DEVICE_VICTIM($s0)
    .endif

    li      $t9,PDF_CODE
    addiu   $t1,$t9,\name\()_runner_end-\name\()_runner
1:  cache   0x14,0($t9)
    addiu   $t9,$t9,32
    bne     $t9,$t1,1b
     nop

    li      $t9,PDF_DEMAND
    .if \spacing || \turn
    /* A load establishes a clean victim, a store makes it dirty
       (VR4300 UM §11.5.1). The row primers follow both preparations. */
    andi    $t0,$s1,PDF_VICTIM_CLEAN
    bnez    $t0,.Lclean\@
     nop
    .endif
    andi    $t0,$s1,PDF_VICTIM_DIRTY
    beqz    $t0,2f
     nop
    .if \device
    move    $t9,$s7
    .else
    li      $t9,PDF_VICTIM
    .endif
    lw      $t0,0($t9)
    li      $t0,PDF_DIRTY
    b       3f
     sw     $t0,0($t9)
    .if \spacing || \turn
.Lclean\@:
    .if \device
    move    $t9,$s7
    .else
    li      $t9,PDF_VICTIM
    .endif
    .endif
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
5:
    .if \device
    move    $t9,$s6
    .elseif \turn
    li      $s6,PDF_FINAL
    andi    $t0,$s1,PDF_TURN_REMOTE
    beqz    $t0,.Lfinal\@
     nop
    li      $s6,PDF_TURN_FAR
.Lfinal\@:
    move    $t9,$s6
    .else
    li      $t9,PDF_FINAL
    .endif
    cache   0x14,0($t9)
    andi    $t0,$s1,PDF_FINAL_COLD
    beqz    $t0,6f
     nop
    cache   0x10,0($t9)
6:  pdf_tags PDF_PRE_TAGS, \turn

    /* No refresh writes. The entire measured aperture must remain
       before the next BANK transition in the stopped 2047 geometry. */
    sru_refresh_poll 4096
    sw      $v0,PDF_EDGE($s0)
    sw      $t7,PDF_EDGE+4($s0)
    beqz    $v1,.Lrestore\@
     addu   $s2,$s2,$t7
    sw      $s2,PDF_GATE($s0)
    sync
    .if \device
    /* Preload the selected pointer before opening any of the three
       rows. The remaining launch and redirect use registers only. */
    lw      $t8,PDF_DEVICE_PRIME($s0)
    li      $t9,PDF_PRIME_POST
    lw      $k0,0($t9)
    li      $t9,PDF_PRIME_FIRST
    lw      $k1,0($t9)
    lw      $v0,0($t8)
    .elseif \turn
    li      $t9,PDF_PRIME_FIRST
    lw      $k0,0($t9)
    li      $t9,PDF_TURN_FAR_PRIME
    lw      $k1,0($t9)
    li      $t9,PDF_PRIME_FINAL
    andi    $t0,$s1,PDF_TURN_VICTIM_ROW
    beqz    $t0,.Lprime\@
     nop
    li      $t9,PDF_TURN_ROW_PRIME
.Lprime\@:
    /* Change only the last access in the victim region. None of
       these uncached accesses targets the victim's payload. */
    andi    $t0,$s1,PDF_TURN_WRITE
    beqz    $t0,.Lread_prime\@
     nop
    li      $v0,PDF_TURN_WORD
    b       .Lprime_done\@
     sw     $v0,0($t9)
.Lread_prime\@:
    lw      $v0,0($t9)
.Lprime_done\@:
    sync
    .else
    li      $t9,PDF_PRIME_POST
    lw      $k0,0($t9)
    li      $t9,PDF_PRIME_FIRST
    lw      $k1,0($t9)
    li      $t9,PDF_PRIME_FINAL
    lw      $v0,0($t9)
    .endif

    li      $a1,PDF_SINK|0x20000000
    li      $t8,PDF_STORED
    li      $a2,PDF_DEMAND
    move    $a3,$s5
7:  mfc0    $t0,$9
    subu    $t0,$t0,$s2
    bltz    $t0,7b
     nop
    li      $t9,PDF_CODE
    addiu   $t9,$t9,.Lpad\@-\name\()_runner+20
    accu_count_phase_jump $s3
.Lpad\@:
    .space 20,0
    b       \name\()_open
     move   $sp,$a2

    .balign 32
\name\()_open:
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
    .if \distance
    or      $t9,$zero,$zero
    .endif
    .if \spacing
    .space 4*(\spacing),0
    .endif
\name\()_store_slots:
    nop
    nop
    .if !\distance
    or      $t9,$zero,$zero
    nop
    nop
    .endif
    .word   0x08000000 | (((PDF_FIRST+24) >> 2) & 0x03ffffff)
     addiu  $t9,$t9,1

    .balign 32
.Lfinish\@:
    move    $sp,$s4
    sw      $t0,PDF_COUNTS($s0)
    sw      $t1,PDF_COUNTS+4($s0)
    sw      $t2,PDF_COUNTS+8($s0)
    sw      $t5,PDF_COUNTS+12($s0)
    sw      $t6,PDF_COUNTS+16($s0)
    sw      $t7,PDF_COUNTS+20($s0)
    .if \distance || \entry
    sw      $a0,PDF_ENTRY_COUNT($s0)
    .endif
    sw      $t4,PDF_SLOT($s0)
    sw      $t9,PDF_MARKER($s0)
    sw      $k0,PDF_PRIMES($s0)
    sw      $k1,PDF_PRIMES+4($s0)
    sw      $v0,PDF_PRIMES+8($s0)
    lui     $t1,0xa470
    lw      $t0,16($t1)
    sw      $t0,PDF_RI_CLOSE($s0)
    pdf_tags PDF_POST_TAGS, \turn
    li      $t9,PDF_DEMAND|0x20000000
    lw      $t0,0($t9)
    sw      $t0,PDF_BACKING($s0)
    .if \device
    lui     $t9,0x2000
    or      $t9,$s7,$t9
    .else
    li      $t9,PDF_VICTIM|0x20000000
    .endif
    lw      $t0,0($t9)
    sw      $t0,PDF_BACKING+4($s0)
    li      $t9,PDF_DEMAND
    cache   0x15,0($t9)
    sync
    ori     $t0,$zero,1
    sw      $t0,PDF_DONE($s0)
.Lrestore\@:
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
    .if \turn
    ld      $s6,56($sp)
    .endif
    .if \device
    ld      $s7,64($sp)
    .endif
    jr      $ra
     addiu  $sp,$sp,64+16*\device

    .balign 32
\name\()_runner_end:

\name\()_final:
    .if \entry
    addiu   $t9,$t9,6
    .else
    addiu   $t9,$t9,4
    .endif
\name\()_destination_count:
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    move    $t4,$t3
    .word   0x08000000 | (((PDF_CODE+.Lfinish\@-\name\()_runner) >> 2) & 0x03ffffff)
     mfc0   $t7,$9
    .endm

    pdf_program pdf, 0, 0, 0, 1
    pdf_program pdf_gap, PDF_GAP_MAX
    pdf_program pdf_turn, 0, 1
    pdf_program pdf_distance, PDF_DISTANCE_MAX-2, 0, 1

pdf_first:
    .org pdf_first+24
    addiu   $t9,$t9,2
    sw      $t8,0($sp)
    .word   0x08000000 | ((PDF_FINAL >> 2) & 0x03ffffff)
     mfc0   $t3,$9
    .org pdf_first+64

pdf_distance_first:
    .org pdf_distance_first+24
    /* Sample the first instruction before the cached SW. The follower
       and destination observe the same PCs and retain their Count taps. */
    mfc0    $a0,$9
    sw      $t8,0($sp)
    .word   0x08000000 | ((PDF_FINAL >> 2) & 0x03ffffff)
     mfc0   $t3,$9
    .org pdf_distance_first+64

pdf_posted_pair:
    sw      $t8,0($a1)
    sw      $t8,8($a1)

    .section .rodata.accu64.after_scopes.final.191.pdf_device,"a",@progbits
    pdf_program pdf_device, 0, 1, 0, 0, 1
    .set pop
