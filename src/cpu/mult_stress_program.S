#include "mult_stress_layout.h"
#include "rdram_fixtures.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.mult_stress,"a",@progbits
    .balign 32
    .globl mst_image
mst_image:
    /* Enter uncached and warm the complete image after entry. Every oracle,
       comparison, counter update and RNG step stays inside this image. */
    li      $t0,ACCU_SCRATCH_BASE+MST_CODE_OFFSET
    addiu   $t1,$t0,MST_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    li      $t0,ACCU_SCRATCH_BASE+MST_CODE_OFFSET+MST_WARM
    jr      $t0
     nop

    .org mst_image+MST_WARM
    ld      $a1,0($a0)
    ld      $a2,8($a0)
    lw      $a3,32($a0)
    move    $t9,$zero
    dli     $v0,2862933555777941757
    dli     $v1,3037000493
.Lmst_case:
    /* Independent unsigned shift/add multiplication. No multiply/divide
       instruction participates in the expected product. Keep low 35 bits,
       accumulate them, then subtract a<<35 when bit 34 was the sign bit. */
    move    $t0,$zero
    dsll    $t1,$a2,29
    dsrl    $t1,$t1,29
    move    $t2,$a1
    li      $t3,35
.Lmst_bit:
    andi    $t4,$t1,1
    beqz    $t4,1f
     nop
    daddu   $t0,$t0,$t2
1:  dsll    $t2,$t2,1
    dsrl    $t1,$t1,1
    addiu   $t3,$t3,-1
    bnez    $t3,.Lmst_bit
     nop
    dsll    $t4,$a2,29
    bgez    $t4,2f
     nop
    dsll32  $t4,$a1,3
    dsubu   $t0,$t0,$t4
2:  dsra32  $t7,$t0,0
    sll     $t8,$t0,0

    /* VR4300 UM ch.16 MULT, MFHI, MFLO; no applicable Appendix D erratum.
       MFHI/MFLO drain the result through normal interlocks. The later RNG
       DMULTU producer is well beyond the two-instruction MFHI/LO hazard. */
    mult    $a1,$a2
    mfhi    $t5
    mflo    $t6
    move    $at,$zero
    beq     $t5,$t7,3f
     nop
    ori     $at,$at,1
3:  beq     $t6,$t8,4f
     nop
    ori     $at,$at,2
4:  beqz    $at,.Lmst_next
     nop
    lw      $t4,44($a0)
    bnez    $t4,5f
     nop
    sd      $a1,48($a0)
    sd      $a2,56($a0)
    sd      $t5,64($a0)
    sd      $t6,72($a0)
    sd      $t7,80($a0)
    sd      $t8,88($a0)
    sw      $t9,96($a0)
5:  andi    $t5,$at,1
    srl     $t6,$at,1
    addu    $t4,$t4,$t5
    addu    $t4,$t4,$t6
    sw      $t4,44($a0)
.Lmst_next:
    /* The upstream affine RNG uses a separate unsigned doubleword multiply.
       Final states are checked against host skip-ahead constants per block. */
    dmultu  $a1,$v0
    mflo    $t0
    daddu   $a1,$t0,$v1
    nop
    dmultu  $a2,$v0
    mflo    $t0
    daddu   $a2,$t0,$v1
    addiu   $t9,$t9,1
    bne     $t9,$a3,.Lmst_case
     nop
    sd      $a1,16($a0)
    sd      $a2,24($a0)
    sw      $t9,36($a0)
    sll     $t0,$t9,1
    sw      $t0,40($a0)
    li      $t0,MST_DONE
    sw      $t0,100($a0)
    jr      $ra
     nop
    .org mst_image+MST_CODE_BYTES
    .set pop
