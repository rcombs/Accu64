#include "ifetch_count_reset_layout.h"
#include "ifetch_dmem_copy_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.ifetch_dmem_copy,"a",@progbits
    .globl dcc_four, dcc_five, dcc_lw, dcc_sw, dcc_shams, dcc_taps, dcc_cart_words
    .globl dcc_five_lw, dcc_independent_sw

    /* Both variants are installed at SCR_DMEM. Only prelude loads
       touch configuration. The timed load is immediately consumed
       (VR4300 UM §4.3). The lone DMEM Count taps retain an unknown
       half (§6.3.3); the SCR caller measures the exact outer halves. */
    .macro dcc_loop name, five
    .balign 32
\name:
    /* SCR retains its opening triplet in t3/t4/t5 until we return. */
    lui     $t1,0xa400
    lw      $t2,(SCR_DMEM & 0xffff)+DCC_CONFIG_OFF($t1)
    lw      $t6,(SCR_DMEM & 0xffff)+DCC_CONFIG_OFF+4($t1)
    lw      $t7,(SCR_DMEM & 0xffff)+DCC_CONFIG_OFF+8($t1)
    ori     $t0,$zero,SCR_TAG
    .org \name+60
    mfc0    $v1,$9
1:
    .if \five
dcc_five_lw:
    lw      $t0,0($t2)
    sw      $t0,0($t6)
    addiu   $t2,$t2,4
    bne     $t6,$t7,1b
     addiu  $t6,$t6,4
    .else
dcc_lw:
    lw      $t0,0($t2)
dcc_sw:
    sw      $t0,(DCC_DEST-DCC_SOURCE)($t2)
    bne     $t2,$t7,1b
     addiu  $t2,$t2,4
    .endif
    mfc0    $v0,$9
    sync
    mfc0    $t9,$9
    jr      $ra
     move   $a2,$t0
    .org \name+DCC_BODY_BYTES
    .endm

    dcc_loop dcc_four, 0
    dcc_loop dcc_five, 1

dcc_shams:
    or      $t0,$t0,$zero
    or      $t1,$t0,$zero
dcc_taps:
    sw      $t9,SCR_SEED($s0)
    sw      $a2,SCR_EARLY($s0)

    /* Give the C setup room to align the cartridge address even when
       the overlay itself starts at a different physical offset. */
    .balign 512
dcc_cart_words:
    .set value,DCC_ROM_FIRST
    .rept 128+DCC_FIRST_OFFSET/4+DCC_WALK_WORDS
    .word value
    .set value,value+DCC_ROM_STEP
    .endr
dcc_independent_sw:
    sw      $zero,0($t6)
    .set pop
