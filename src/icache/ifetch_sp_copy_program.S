#include "ifetch_count_reset_layout.h"
#include "ifetch_sp_copy_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.ifetch_sp_copy,"a",@progbits
    .balign 32
    .globl scs_body, scs_slots, scs_cart_words
scs_body:
    /* SCR1 supplies the iteration count and independent store value.
       Only the source immediates and the two treatment words change. */
    mfc0    $v1,$9
    lui     $t1,SCS_SOURCE>>16
    ori     $t1,$t1,SCS_SOURCE&0xffff
    lui     $t2,SCS_DEST>>16
    ori     $t2,$t2,SCS_DEST&0xffff
    move    $t6,$s3
    move    $a1,$zero
    nop
    .org scs_body+SCS_LOAD_OFF
.Lloop:
    or      $t0,$s6,$zero
    addiu   $t1,$t1,4            /* Independent load-delay instruction (VR4300 UM §4.3). */
    .org scs_body+SCS_STORE_OFF
    or      $t8,$s6,$t2
    addu    $a1,$a1,$t0
    addiu   $t6,$t6,-1
    bnez    $t6,.Lloop
     addiu  $t2,$t2,4

    .org scs_body+SCS_TERMINAL_OFF
    mfc0    $a3,$9
    sync                         /* VR4300 UM §3.1: load/store ordering, SYNC is a NOP. */
    .rept 8
    nop
    .endr
    .org scs_body+SCS_DRAIN_OFF
    mfc0    $v0,$9
    jr      $ra
     nop
    .org scs_body+SCR_BODY_BYTES
scs_slots:
    lw      $t0,0($t1)
    sw      $s6,0($t2)
    sw      $t0,0($t2)

    /* Pick a full page-aligned read span at runtime, anywhere within
       these immutable overlay bytes. No cartridge write is needed. */
    .balign 16
scs_cart_words:
    .set scs_word, SCS_CART_FIRST
    .rept SCS_CART_SWEEP_WORDS
    .word scs_word
    .set scs_word, scs_word+SCS_CART_STEP
    .endr

    .balign 32
    .globl sfi_body
sfi_body:
    /* The SCR caller seeds the same destination register before the
       runway. The optional store replaces one independent ALU word. */
    mfc0    $v1,$9
    move    $t2,$s3
    ori     $a1,$zero,SCR_TAG
    .rept SFI_TERMINAL_SLOT - 3
    or      $t8,$s6,$t2
    .endr
    mfc0    $a3,$9
    sync
    .rept 8
    nop
    .endr
    mfc0    $v0,$9
    jr      $ra
     nop
    .org sfi_body+4*SFI_WORDS

#include "spa_register_body.inc"
    .globl spa_body
    spa_register_body spa_body

    .balign 32
    .globl sac_body, sac_branch, sac_taps
sac_body:
    /* Keep source initialization at the same offsets as SCS1.
       The internal taps delimit the final trip's data requests. */
    mfc0    $v1,$9
    lui     $t1,SCS_SOURCE>>16
    ori     $t1,$t1,SCS_SOURCE&0xffff
    lui     $t2,SCS_DEST>>16
    ori     $t2,$t2,SCS_DEST&0xffff
    move    $t6,$s3
    move    $a1,$zero
    nop
.Lsac_loop:
    mfc0    $t9,$9
    .org sac_body+SAC_BEFORE_2_OFF
    or      $t8,$s6,$zero       /* SW with two slots remaining. */
    or      $t8,$s6,$zero       /* SW with one, or taken branch. */
    or      $t8,$s6,$zero       /* Straight SW adjacent to LW. */
    .org sac_body+SAC_LOAD_OFF
    or      $t0,$s6,$zero       /* Replaced by the PI LW. */
    or      $t8,$s6,$zero       /* Adjacent SW after LW. */
    or      $t8,$s6,$zero       /* SW after one independent slot. */
    .org sac_body+SAC_ACCUM_OFF
    addu    $a1,$a1,$t0
    mfc0    $a2,$9
    addiu   $t1,$t1,4
    addiu   $t6,$t6,-1
    bnez    $t6,.Lsac_loop
     addiu  $t2,$t2,4
    mfc0    $a3,$9
    sync
    .rept 4
    nop
    .endr
    mfc0    $v0,$9
    jr      $ra
     nop
    .org sac_body+SCR_BODY_BYTES
sac_branch:
    beq     $zero,$zero,2f     /* Branch over the straight slot. */
     nop
    nop
2:
sac_taps:
    sw      $t9,SCR_SEED($s0)
    sw      $a2,SCR_EARLY($s0)

    .globl spm_words
spm_words:
    /* All short bodies prepare this same base before either bank can
       be addressed. Exactly one ALU slot can become a store. */
    lui     $t2,0xa400
    sw      $s6,SCS_DEST & 0xffff($t2)
    sw      $s6,(SCS_DEST + 0x1000) & 0xffff($t2)
    /* The absolute caller already exports s4/s5 in its otherwise
       unused BANK slots, then restores both saved registers. */
    mfc0    $s4,$9
    mfc0    $s5,$9

    .globl spl_words
spl_words:
    ori     $s4,$zero,0x6211
    ori     $s5,$zero,0x6212
    lw      $s4,(SCS_DEST + 0x1000) & 0xffff($t2)
    lw      $s5,(SCS_DEST + 0x1004) & 0xffff($t2)
    lw      $s4,SCS_DEST & 0xffff($t2)

    .globl smt_words
smt_words:
    ori     $t1,$zero,SMT_SECOND_DATA
    sw      $t1,(SCS_DEST + 0x1004) & 0xffff($t2)
    lw      $s4,SMT_SOURCE & 0xffff($t2)
    lw      $s5,(SMT_SOURCE + 4) & 0xffff($t2)

    .globl smt_redirect_words
smt_redirect_words:
    beq     $zero,$zero,1f       /* Relocated from slot 9 to target slot 12. */
     nop
    ori     $s5,$zero,0x62ee    /* Execution exposes a failed redirect. */
1:
    lw      $s4,SMT_DMEM_SOURCE & 0xffff($t2)

    .globl smt_xor_words
smt_xor_words:
    lui     $t1,SMT_XOR_INPUT>>16
    ori     $t1,$t1,SMT_XOR_INPUT&0xffff
    xor     $s5,$t1,$s6         /* Same value without a load-use dependency. */
    xor     $s5,$s4,$s6         /* Immediate use after the same LW. */

    .balign 32
    .globl cwh_body, cwh_ops
cwh_body:
    /* Keep every instruction of the six-slot loop in halted IMEM.
       Only the LW and its preceding delay-slot SW are treatments. */
    mfc0    $v1,$9
    lui     $t1,0xb000
    ori     $t1,$t1,0
    lui     $t2,SCS_DEST>>16
    ori     $t2,$t2,SCS_DEST&0xffff
    ori     $t6,$zero,0
    mfc0    $t9,$9
.Lcwh_loop:
    or      $t0,$s6,$zero
    addiu   $t1,$t1,4
    addiu   $t2,$t2,4
    addiu   $t6,$t6,-1
    bnez    $t6,.Lcwh_loop
     or     $t8,$s6,$t2
    mfc0    $a2,$9
    move    $s4,$t0
    move    $s5,$t1
    ori     $a1,$zero,SCR_TAG
    mfc0    $a3,$9
    sync
    .rept 4
    nop
    .endr
    mfc0    $v0,$9
    jr      $ra
     nop
    .org cwh_body+SCR_BODY_BYTES
cwh_ops:
    lw      $t0,0($t1)
    sw      $t0,-4($t2)

    .globl smt_operand_words
smt_operand_words:
    lui     $s4,SMT_XOR_INPUT>>16
    ori     $s4,$s4,SMT_XOR_INPUT&0xffff
    ori     $t1,$zero,0x6211
    lw      $t1,SMT_SOURCE & 0xffff($t2)
    xor     $s5,$s6,$s4
    xor     $s5,$s6,$t1
    addu    $s5,$s4,$s6
    addu    $s5,$t1,$s6
    /* The absolute caller records RI elsewhere. Save the other
       candidate GPR in its unused pre-read word after Count closes. */
    sw      $t1,SCR_RI($s0)

    .globl smt_route_sentinel
smt_route_sentinel:
    /* The XOR owns s5. The deliberately skipped instruction writes
       the pre-established return tag instead. */
    ori     $a1,$zero,0x62ee

#include "ifetch_sp_guard_program.inc"
    .set pop
