#include "status_irq_recognition_layout.h"
#include "count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.status_irq_recognition,"a",@progbits
    .balign 32
    .globl status_irq_image, status_irq_vector

/* a0 = fixed live record, a1 = guarded DPC origin, a2 = quiet Status,
   a3 = desired phase. Load every input before warming the fixed image. */
status_irq_image:
    lw      $v0,SIR_INPUT_STATUS($a0)
    lw      $v1,SIR_ENABLE_STATUS($a0)
    lw      $t0,SIR_SW_PENDING($a0)
    lw      $t1,SIR_COMPARE_LEAD($a0)
    lw      $t2,SIR_WAIT($a0)
    lw      $t8,SIR_SP_COMMAND($a0)
    li      $t3,SIR_CODE
    addiu   $t4,$t3,SIR_IMAGE_BYTES
1:  cache   0x14,0($t3)
    addiu   $t3,$t3,32
    bne     $t3,$t4,1b
     nop
    li      $t3,SIR_VECTOR
    cache   0x14,0($t3)
    cache   0x14,32($t3)
    sync

    /* Arm all three input mechanisms at the same PCs. An inactive timer
       gets a future match; an inactive SP source gets a clear strobe. */
    mtc0    $v0,$12
    lui     $t3,0xa404
    mtc0    $t0,$13
    sw      $t8,16($t3)
    sync
    mfc0    $k0,$9
    nop
    nop
    addu    $t1,$t1,$k0
    mtc0    $t1,$11
    addu    $t2,$t2,$k0
    ori     $t6,$zero,512
1:  mfc0    $t4,$9
    nop
    nop
    subu    $t5,$t4,$t2
    bgez    $t5,2f
     addiu  $t6,$t6,-1
    bnez    $t6,1b
     nop
2:  mfc0    $t5,$11
    mfc0    $t6,$13
    mfc0    $t7,$12
    sw      $k0,SIR_ARM($a0)
    sw      $t4,SIR_SETTLED($a0)
    sw      $t1,SIR_COMPARE($a0)
    sw      $t5,SIR_READBACK($a0)
    sw      $t6,SIR_PRE_CAUSE($a0)
    sw      $t7,SIR_PRE_STATUS($a0)
    sync

    /* §§6.3.3–7. No data accesses from the phase gate through the last
       closing/vector tap. The original opening half survives the vector. */
    li      $t9,SIR_CODE
    addiu   $t9,$t9,.Lpad-status_irq_image+20
    move    $t8,$zero
    accu_count_phase_jump $a1
.Lpad:
    .rept 5
    nop
    .endr
    b       .Lopening
     nop

    .org status_irq_image+SIR_RUNWAY-48
.Lopening:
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
    nop
    mtc0    $v1,$12
.Lrunway:
    /* The first ORI can be replaced by a taken branch to slot 3. */
    .set sir_marker,1
    .rept SIR_SLOTS
    ori     $t8,$t8,sir_marker
    .set sir_marker,sir_marker*2
    .endr
    mfc0    $k0,$9
    nop
    nop
    mfc0    $k1,$9
    nop
    nop
    mfc0    $t6,$9
    b       .Lcollect
     move   $t7,$zero

    .org status_irq_image+SIR_COLLECT
.Lcollect:
    mfc0    $t0,$13
    mfc0    $t1,$14
    mfc0    $t2,$12
    sw      $t3,SIR_OPEN($a0)
    sw      $t4,SIR_OPEN+4($a0)
    sw      $t5,SIR_OPEN+8($a0)
    sw      $k0,SIR_CLOSE($a0)
    sw      $k1,SIR_CLOSE+4($a0)
    sw      $t6,SIR_CLOSE+8($a0)
    sw      $t7,SIR_HIT($a0)
    sw      $t0,SIR_CAUSE($a0)
    sw      $t1,SIR_EPC($a0)
    sw      $t2,SIR_STATUS($a0)
    sw      $t8,SIR_MARKERS($a0)

    /* Recover only after capturing the whole entry frame. Jump to the
       same exit for every exception, regardless of the captured EPC. */
    beqz    $t7,.Lmask
     nop
    ori     $t0,$a2,2
    mtc0    $t0,$12
    li      $t0,SIR_CODE
    addiu   $t0,$t0,.Lreturn-status_irq_image
    mtc0    $t0,$14
    nop
    nop
    nop
    eret
    nop
.Lmask:
    mtc0    $a2,$12
    nop
    nop
    nop
.Lreturn:
    mfc0    $t0,$13
    mfc0    $t1,$12
    ori     $t2,$zero,1
    sw      $t0,SIR_RETURN_CAUSE($a0)
    sw      $t1,SIR_RETURN_STATUS($a0)
    jr      $ra
     sw     $t2,SIR_COMPLETE($a0)
    .org status_irq_image+SIR_IMAGE_BYTES

status_irq_vector:
    mfc0    $k0,$9
    nop
    nop
    mfc0    $k1,$9
    nop
    nop
    mfc0    $t6,$9
    .word   0x08000000 | (((SIR_CODE + SIR_COLLECT) >> 2) & 0x03ffffff)
     ori    $t7,$zero,1
    .org status_irq_vector+SIR_VECTOR_BYTES
    .set pop
