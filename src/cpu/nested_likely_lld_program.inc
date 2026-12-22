#include "nested_likely_lld_layout.h"

    .balign 32
    .globl accu_nll_code
accu_nll_code:
    .macro nll_address reg,label
    lui     \reg,%hi(ACCU_SCRATCH_BASE + JSI_CODE_OFFSET + (\label - accu_nll_code))
    addiu   \reg,\reg,%lo(ACCU_SCRATCH_BASE + JSI_CODE_OFFSET + (\label - accu_nll_code))
    .endm

    /* Snapshots preserve the LLD destination and the path marker. */
    .macro nll_frame offset
    dmfc0   $t0,$14
    dmfc0   $t1,$8
    mfc0    $t2,$13
    mfc0    $t4,$12
    lui     $t5,0xa430
    lw      $t5,8($t5)
    sd      $t0,\offset($a0)
    sd      $t1,\offset+8($a0)
    sw      $t2,\offset+16($a0)
    sw      $t4,\offset+20($a0)
    sw      $t5,\offset+24($a0)
    sw      $k0,\offset+28($a0)
    .endm

    /* a0 is the fixed live state, a1 is the load address, a2 selects controls. */
    nll_address $t0,accu_nll_code
    nll_address $t1,accu_nll_end
1:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    lui     $t0,0x8000
    cache   0x14,0x180($t0)
    li      $v0,-2
    move    $t3,$zero
    ld      $a3,NLL_GUARD($a0)
    /* Prime BadVAddr independently before seeding the actual BD/EPC. */
nll_prime:
    lw      $t0,NLL_PRIME_BAD($zero)
    b       nll_done
     nop
nll_break:
    li      $v0,-1
    .globl accu_nll_seed, accu_nll_phase
accu_nll_seed:
    break   0x61
    b       nll_done
     nop

accu_nll_phase:
    move    $v0,$zero
    move    $k0,$zero
    nll_frame NLL_PRE
    andi    $t1,$a2,NLL_ANNUL
    andi    $t2,$a2,NLL_BYPASS
    li      $t4,-1
    .globl accu_nll_bypass, accu_nll_bgtz, accu_nll_beql, accu_nll_slot
accu_nll_bypass:
    bnez    $t2,nll_bypassed
     nop
    /* VR4300 Chapter 16 specifies each opcode independently. The
       nested outcome and reserved BGTZ rt bits are console observations. */
accu_nll_bgtz:
    bgtz    $t4,nll_first
accu_nll_beql:
     beql   $t1,$zero,nll_second
accu_nll_slot:
      lld   $a3,0($a1)
nll_annulled:
    li      $t3,NLL_FALLTHROUGH
    b       nll_done
     nop
nll_first:
    li      $t3,NLL_FIRST_TARGET
    b       nll_done
     nop
nll_second:
    li      $t3,NLL_SECOND_TARGET
    b       nll_done
     nop
nll_bypassed:
    li      $t3,NLL_BYPASS_TARGET
    b       nll_done
     nop

    .globl accu_nll_refill, accu_nll_extended, accu_nll_general
accu_nll_refill:
    b       nll_vector
     li     $k0,1
accu_nll_extended:
    b       nll_vector
     li     $k0,2
accu_nll_general:
    b       nll_vector
     li     $k0,3
nll_vector:
    bgez    $v0,nll_done
     li     $t2,-1
    beq     $v0,$t2,nll_seed_frame
     nop

    /* A primer exception must be AdEL at the non-delay-slot LW. */
    mfc0    $t0,$13
    mfc0    $t1,$14
    lui     $t2,0x8000
    ori     $t2,$t2,0x7c
    and     $t0,$t0,$t2
    li      $t2,0x10
    bne     $t0,$t2,nll_done
     nop
    nll_address $t2,nll_prime
    bne     $t1,$t2,nll_done
     nop
    li      $t2,3
    bne     $k0,$t2,nll_done
     nop
    nll_address $t0,nll_break
    b       nll_eret
     nop

nll_seed_frame:
    nll_frame NLL_SEED
    nll_address $t0,accu_nll_phase
    andi    $t1,$a2,NLL_EXL
    beqz    $t1,nll_eret
     nop
    jr      $t0
     nop

nll_done:
    nll_frame NLL_POST
    sd      $a3,NLL_VALUE($a0)
    sw      $t3,NLL_PATH($a0)
    /* All exits clear the reservation and return in ordinary kernel mode. */
    mfc0    $t0,$12
    ori     $t0,$t0,2
    mtc0    $t0,$12
    nll_address $t0,nll_return
    nop
nll_eret:
    mtc0    $t0,$14
    nop
    nop
    nop
    eret
     nop
nll_return:
    li      $t0,1
    jr      $ra
     sw     $t0,NLL_RETURNED($a0)
    .balign 32
    .globl accu_nll_end
accu_nll_end:
