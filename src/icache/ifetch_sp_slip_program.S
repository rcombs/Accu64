#include "ifetch_count_reset_layout.h"
#include "ifetch_sp_slip_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.ifetch_sp_slip,"a",@progbits
    .balign 32
    .globl slp_image,slp_image_end,slp_count_word,slp_trip,slp_long_trip,slp_tail,slp_tail_end,slp_ops

slp_image:
    mfc0    $v1,$9
    lui     $t2,0xa400
slp_count_word:
    ori     $a0,$zero,0
    move    $s4,$zero
    move    $s5,$zero
    ori     $a1,$zero,SCR_TAG
    or      $t8,$s6,$zero
    mfc0    $t9,$9

    /* Identical opening slots in the short and long trips. The long
       path has four additional independent instructions. The taken
       backedge returns to the short path. See VR4300 UM §§4.3, 4.9, 6.3.3. */
    .macro slp_work
    addiu   $s4,$s4,1
    move    $t0,$s6             /* LW in the two mixed arms. */
    xor     $t1,$s6,$zero       /* Immediate dependent XOR in one arm. */
    or      $t8,$s6,$zero       /* SW in the two mixed arms. */
    addu    $s5,$s5,$t0
    or      $t8,$s6,$zero
    or      $t8,$s6,$zero
    or      $t8,$s6,$zero
    .endm

slp_trip:
    slp_work
    addiu   $a0,$a0,-1
    or      $t8,$s6,$zero
    beqz    $a0,slp_tail
     or     $t8,$s6,$zero
    .if . - slp_trip != SLP_SHORT_WORDS*4
    .error "SLP short trip changed size"
    .endif
slp_long_trip:
    slp_work
    .rept 5
    or      $t8,$s6,$zero
    .endr
    addiu   $a0,$a0,-1
    bnez    $a0,slp_trip
     or     $t8,$s6,$zero
    .if . - slp_long_trip != SLP_LONG_WORDS*4
    .error "SLP long trip changed size"
    .endif

slp_tail:
    /* Each equal-prefix image first diverges here, at its own cut.
       These Count reads bracket the return shoulder after the cut. */
    mfc0    $a2,$9
    sync
    or      $t8,$s6,$zero
    or      $t8,$s6,$zero
    mfc0    $a3,$9
    or      $t8,$s6,$zero
    or      $t8,$s6,$zero
    mfc0    $v0,$9
    jr      $ra
     nop
slp_tail_end:
    .org slp_image+SLP_IMAGE_WORDS*4
slp_image_end:

slp_ops:
    lw      $t0,SLP_SOURCE($t2)
    xor     $t1,$t0,$zero
    sw      $t0,SLP_DEST($t2)
    sw      $t1,SLP_DEST($t2)
    /* The warmed caller already publishes t9 in SCR_SEED. */
    .globl slp_suffix_tap
slp_suffix_tap:
    mfc0    $t9,$9
    .set pop
