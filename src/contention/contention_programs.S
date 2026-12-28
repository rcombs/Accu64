#include "contention.h"
#include "rdram_fixtures.h"

#define MIX_LAUNCHED (ACCU_SCRATCH_BASE + ACCU_CONTENTION_LAUNCHED_OFFSET)

    .set noreorder
    .set noat

    .macro launch offset, bit, dp=0
    lw $t2,\offset($a0)
    beqz $t2,1f
     lw $t1,\offset+4($a0)
    lui $t8,%hi(MIX_LAUNCHED)
    lw $t7,%lo(MIX_LAUNCHED)($t8)
    ori $t7,$t7,\bit
    sw $t7,%lo(MIX_LAUNCHED)($t8)
    .if \dp
      lui $t9,0xa410
      lw $t7,MIX_DP_BASE($a0)
      sw $t7,0($t9)
      sync
    .endif
    sw $t1,0($t2)
1:
    .endm

    .macro mixed_program name, long=0, matched=0
    .section .text.\name,"ax",@progbits
    .p2align 5
    .globl \name
    .ent \name
\name:
    .if \matched
      li $t0,MIX_MATCHED_CODE
      addiu $t1,$t0,MIX_MATCHED_BYTES
12:   cache 0x14,0($t0)
      addiu $t0,$t0,32
      bne $t0,$t1,12b
       nop
    .endif
    or $a3,$zero,$zero
    lw $t0,MIX_DATA($a0)
    .if \long
      ori $t2,$zero,256
    .endif
    /* Execute the SAME body once with all launch writes suppressed, then
     * stay inside this routine through setup and measurement. No C return
     * or competing code can displace its instruction lines after warming. */
    b 8f
     nop
2:
    lw $t0,MIX_DATA($a0)
    sync
    lw $t2,MIX_LOCK($a0)
    beqz $t2,6f
     nop
    .if \matched && \long
      /* Bracket the scheduled line after the untimed load train. Waiting
       * for RI after this point could move the offer to another line. */
      lw $t1,MIX_START($a0)
      lui $t9,0xa440
      mfc0 $t3,$9
      lui $t7,0x1c
      addu $t3,$t3,$t7
      addiu $t1,$t1,-2
      ori $a1,$zero,2
.Lmix_beam\@:
      mfc0 $t7,$9
      lw $t4,16($t9)
      andi $t4,$t4,0x3fe
      bne $t4,$t1,.Lmix_beam_next\@
       subu $t6,$t7,$t3
      beqz $a1,.Lmix_beam_edge\@
       addu $t1,$t1,$a1
      move $a1,$zero
.Lmix_beam_next\@:
      bltz $t6,.Lmix_beam\@
       move $t5,$t7
      b .Lmix_anchor_fail\@
       nop
.Lmix_beam_edge\@:
      mfc0 $t8,$9
      addiu $t6,$t8,MIX_SI_BANK_AGE
.Lmix_bank_gate\@:
      mfc0 $t7,$9
      subu $t7,$t7,$t6
      bltz $t7,.Lmix_bank_gate\@
       nop
      lui $t6,0xa470
      lw $t4,16($t6)
      srl $t6,$t4,MIX_RI_BANK_SHIFT
      andi $t6,$t6,MIX_RI_ENABLE_BANK_MASK
      lw $a2,MIX_EDGE_FAIL($a0)
      sltiu $t7,$t6,2
      bnez $t7,.Lmix_anchor_fail\@
       nop
      beqz $a2,.Lmix_bank_matched\@
       nop
      beq $t6,$a2,.Lmix_bank_matched\@
       nop
      /* Wait for the same scanline in a field with the requested BANK.
       * No device has been offered work on a rejected opening. */
      addiu $t1,$t1,-2
      b .Lmix_beam\@
       ori $a1,$zero,2
.Lmix_bank_matched\@:
      sw $t4,MIX_LOCK($a0)
      sw $zero,MIX_EDGE_FAIL($a0)
      move $t7,$t8
      b 9f
       move $a1,$t5
    .else
    /* Same read-only 0->1 refresh-bank witness as the single-master suite.
     * Both arms of an anchored profile use it. Bracket the observed edge. */
    lui $t9,0xa470
    lui $t3,1
    ori $t2,$zero,65535
    or $a2,$zero,$zero
    mfc0 $a1,$9
    nop
    nop
3:
    mfc0 $t6,$9
    nop
    nop
    lw $t4,16($t9)
    and $t4,$t4,$t3
    mfc0 $t7,$9
    nop
    nop
    bnez $t4,4f
     nop
    ori $a2,$zero,1
    b 5f
     nop
4:
    bnez $a2,9f
     nop
5:
    or $a1,$t6,$zero
    addiu $t2,$t2,-1
    bnez $t2,3b
     nop
    .endif
.Lmix_anchor_fail\@:
    ori $t2,$zero,1
    sw $t2,MIX_EDGE_FAIL($a0)
    jr $ra
     nop
9:
    sw $a1,MIX_EDGE_LO($a0)
    sw $t7,MIX_EDGE_HI($a0)
    .if \matched
      /* Use a common offer age after the observed transition. */
      .if \long
        addiu $t7,$t7,MIX_SI_OFFER_AGE
      .else
        addiu $t7,$t7,MIX_OFFER_AGE
      .endif
13:   mfc0 $t6,$9
      subu $t2,$t6,$t7
      bltz $t2,13b
       nop
      sw $t6,MIX_START($a0)
    .endif
6:
    launch MIX_SLOT0, 1, 1
    launch MIX_SLOT1, 2
    launch MIX_SLOT2, 4
    lw $t1,MIX_SLOT0+8($a0)
    lw $t3,0($t1)
    lw $t1,MIX_SLOT1+8($a0)
    lw $t4,0($t1)
    lw $t1,MIX_SLOT2+8($a0)
    lw $t5,0($t1)
    /* Five-cycle steps AFTER the last MMIO read preserve the intended
     * CPU/Count/RCP phase sweep. No later MMIO until after the ending stamp. */
    lw $t2,MIX_DELAY($a0)
    beqz $t2,7f
     nop
10:
    addiu $t2,$t2,-1
    nop
    nop
    bnez $t2,10b
     nop
7:
    .if \long
      ori $t2,$zero,256
    .endif
    mfc0 $t6,$9
    nop
    nop
8:
    .if \long
11:
      .rept 16
        lw $t0,0($t0)
      .endr
      addiu $t2,$t2,-1
      bnez $t2,11b
       nop
    .else
      .rept 64
        lw $t0,0($t0)
      .endr
    .endif
    or $t0,$t0,$zero    /* Consume the final load before the ending stamp. */
    beqz $a3,2b
     ori $a3,$zero,1
    sync
    mfc0 $t7,$9
    nop
    nop
    subu $v0,$t7,$t6
    lw $t1,MIX_SLOT0+8($a0)
    lw $t8,0($t1)
    lw $t1,MIX_SLOT1+8($a0)
    lw $t9,0($t1)
    lw $t1,MIX_SLOT2+8($a0)
    lw $a1,0($t1)
    sw $t3,MIX_PRE($a0)
    sw $t4,MIX_PRE+4($a0)
    sw $t5,MIX_PRE+8($a0)
    sw $t8,MIX_POST($a0)
    sw $t9,MIX_POST+4($a0)
    sw $a1,MIX_POST+8($a0)
    sw $v0,MIX_ELAPSED($a0)
    sw $t0,MIX_FINAL($a0)
    .if !\matched
      sw $t6,MIX_START($a0)
    .else
      /* Keep the gate and the actual load opening separate. The extra
       * store follows the final stamp and all device witnesses. */
      sw $t6,MIX_LOAD_OPEN($a0)
    .endif
    jr $ra
     nop
    .end \name
    .endm

    mixed_program accu_contention_load
    mixed_program accu_contention_load_long, 1

    mixed_program accu_contention_load_matched, 0, 1
    .org accu_contention_load_matched + MIX_MATCHED_BYTES, 0
    .globl accu_contention_load_matched_end
accu_contention_load_matched_end:

    mixed_program accu_contention_load_matched_long, 1, 1
    .org accu_contention_load_matched_long + MIX_MATCHED_BYTES, 0
    .globl accu_contention_load_matched_long_end
accu_contention_load_matched_long_end:
