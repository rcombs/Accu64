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

#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"
#include "ifetch_sp_cart_pipeline_layout.h"

    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl cpd_runner, cpd_ops
cpd_runner:
    /* Inputs alias the unused sample until the close. The caller's saved
       registers are in the same fixed live record as the returned stamps. */
    sd      $ra,CPD_SAVED($a0)
    sd      $s0,CPD_SAVED+8($a0)
    sd      $s1,CPD_SAVED+16($a0)
    sd      $s2,CPD_SAVED+24($a0)
    sd      $s3,CPD_SAVED+32($a0)
    sd      $s4,CPD_SAVED+40($a0)
    sd      $s5,CPD_SAVED+48($a0)
    sd      $s6,CPD_SAVED+56($a0)
    move    $s0,$a0
    move    $s1,$a2
    lw      $s3,CPD_DRAIN($s0)
    li      $t0,SCR_RUNNER
    addiu   $t1,$t0,SCR_RUN_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    lw      $t1,CPD_SOURCE($s0)
    lw      $a2,CPD_DATA($s0)
    sru_refresh_poll 4096
    move    $s4,$v0
    move    $s5,$t7
    beqz    $v1,.Lcpd_restore
     lw     $s2,16($t9)
    /* Load the destination before the last access to the uncached
       primer, then keep the timed state in GPRs. */
    lw      $t2,CPD_DEST($s0)
    li      $t0,SCR_PRIME | 0x20000000
    lw      $s6,0($t0)
    addu    $t0,$s5,$s3
2:  mfc0    $t3,$9
    subu    $t3,$t3,$t0
    bltz    $t3,2b
     nop
    lui     $t9,SCR_RUNNER>>16
    ori     $t9,$t9,(SCR_RUNNER & 0xffff)+(.Lcpd_gate-cpd_runner)+20
    accu_count_phase_jump $s1

    .balign 32
.Lcpd_gate:
    .rept 5
    nop
    .endr
    b       .Lcpd_open
     nop
.Lcpd_open:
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
    jalr    $a1
     nop
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9

    /* Closing and drain have separate stamps. No MMIO or spill before
       the closing triplet and the VR4300 SYNC. */
    mfc0    $a0,$9
    sync
    mfc0    $a3,$9
    sw      $t3,CPD_OPEN($s0)
    sw      $t4,CPD_OPEN+4($s0)
    sw      $t5,CPD_OPEN+8($s0)
    sw      $t6,CPD_CLOSE($s0)
    sw      $t7,CPD_CLOSE+4($s0)
    sw      $t8,CPD_CLOSE+8($s0)
    sw      $s4,CPD_EDGE($s0)
    sw      $s5,CPD_EDGE+4($s0)
    sw      $s2,CPD_RI($s0)
    sw      $v1,CPD_ENTRY($s0)
    sw      $v0,CPD_TERMINAL($s0)
    sw      $a0,CPD_DRAIN($s0)
    sw      $a3,CPD_DRAIN+4($s0)
    sw      $t0,CPD_DATA($s0)
    sw      $t1,CPD_SOURCE($s0)
    sw      $t2,CPD_DEST($s0)
    lui     $t9,0xa470
    lw      $t9,16($t9)
    sw      $t9,CPD_RI+4($s0)
    addiu   $t9,$zero,1
    sw      $t9,CPD_DONE($s0)
.Lcpd_restore:
    move    $t0,$s0
    ld      $ra,CPD_SAVED($t0)
    ld      $s0,CPD_SAVED+8($t0)
    ld      $s1,CPD_SAVED+16($t0)
    ld      $s2,CPD_SAVED+24($t0)
    ld      $s3,CPD_SAVED+32($t0)
    ld      $s4,CPD_SAVED+40($t0)
    ld      $s5,CPD_SAVED+48($t0)
    ld      $s6,CPD_SAVED+56($t0)
    jr      $ra
     nop
    .org cpd_runner+SCR_RUN_BYTES

/* Instructions copied individually into the two worker layouts. */
cpd_ops:
    mfc0    $v1,$9
    lw      $t0,0($t1)
    or      $t0,$s6,$zero
    addiu   $t1,$t1,4
    addiu   $t2,$t2,4
    addiu   $a2,$a2,-1
    bnez    $a2,.
    sw      $t0,-4($t2)
    sw      $s6,-4($t2)
    or      $t0,$t0,$zero
    b       .
    mfc0    $v0,$9
    jr      $ra
    nop
    lui     $t9,SCR_IMEM>>16
    ori     $t9,$t9,SCR_IMEM&0xffff
    jr      $t9
     nop
    .set pop
