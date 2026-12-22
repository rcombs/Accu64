#include "si_posted_phase.h"

    .set noreorder
    .set noat
    .section .text.accu64.after_scopes.final.si_posted_phase_program,"ax",@progbits
    .balign 32
    .globl accu_si_posted_phase_access
    .ent accu_si_posted_phase_access
accu_si_posted_phase_access:
    /* a0: sample, a1: plan. Load the plan before warming the timed body. */
    lw      $t0,16($a1)
    sll     $t0,$t0,2
    la      $v1,.Lread_open
    subu    $v1,$v1,$t0
    lw      $t3,12($a1)
    lw      $a2,4($a1)
    lw      $a3,8($a1)
    lw      $a1,0($a1)
    la      $t0,accu_si_posted_phase_access
    la      $t1,.Lend
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    lui     $t8,0xa052
    sync
    lw      $t0,0x40($t8)
    /* Same quiet read-return witness as the posted-store phase fixture. */
    .macro reference offset
    .balign 32
    mfc0    $t0,$9
    nop
    nop
    nop
    nop
    mfc0    $t1,$9
    nop
    lw      $t2,0x40($t8)
    xor     $zero,$zero,$zero
    mfc0    $t4,$9
    mfc0    $t5,$9
    sw      $t0,PIF_PHASE_ANCHORS+\offset+0($a0)
    sw      $t1,PIF_PHASE_ANCHORS+\offset+4($a0)
    sw      $t4,PIF_PHASE_ANCHORS+\offset+8($a0)
    sw      $t5,PIF_PHASE_ANCHORS+\offset+12($a0)
    sw      $t2,PIF_PHASE_ANCHORS+\offset+16($a0)
    .endm
    reference 0
    .rept 121
    nop
    .endr
    reference 20
    .rept 157
    nop
    .endr
    reference 40

    lui     $t6,0xa480
    lui     $t7,0xa430
    li      $t2,0xaaaaaaab
    la      $t8,.Lstore_aperture
    /* Choose a pre-store slide from the current half-Count label. The
       witness above calibrates the RCP residue independently on each visit. */
.Lbasis:
    mfc0    $t0,$9
    mfc0    $t1,$9
    multu   $t0,$t2
    .rept 12
    nop
    .endr
    mfhi    $t2
    srl     $t2,$t2,1
    sll     $t4,$t2,1
    addu    $t4,$t4,$t2
    subu    $t4,$t0,$t4
    sll     $t4,$t4,1
    subu    $t1,$t1,$t0
    addu    $t4,$t4,$t1
    subu    $t4,$t3,$t4
    sra     $t2,$t4,31
    andi    $t2,$t2,6
    addu    $t4,$t4,$t2
    sll     $t4,$t4,2
    subu    $t8,$t8,$t4
    jr      $t8
     nop
    .rept 5
    nop
    .endr
.Lstore_aperture:
    mfc0    $t3,$9
    nop
    nop
    nop
    nop
    mfc0    $t0,$9
    b       .Loffered
     sw     $a3,0($a2)
.Lstore:
    .if (.Lstore-.Lbasis)/4 - 6 != 38
    .error "Unexpected pre-store phase slide"
    .endif
.Loffered:
    mfc0    $t1,$9
    jr      $v1
     nop
    .rept 16
    nop
    .endr
.Lread_open:
    mfc0    $t2,$9
    lw      $t4,0($a1)
    or      $t4,$t4,$zero
    mfc0    $t5,$9
    mfc0    $v1,$9
    mfc0    $t8,$9
    lw      $t6,24($t6)
    lw      $t7,8($t7)
    mfc0    $t9,$9
    sw      $t0,PIF_CONTROL_OFFER($a0)
    sw      $t1,PIF_CONTROL_OFFER+4($a0)
    sw      $t2,PIF_CONTROL_READ($a0)
    sw      $t5,PIF_CONTROL_READ+4($a0)
    sw      $t4,PIF_CONTROL_VALUE($a0)
    sw      $t8,PIF_CONTROL_POST($a0)
    sw      $t9,PIF_CONTROL_POST+4($a0)
    sw      $t6,PIF_CONTROL_POST+8($a0)
    sw      $t7,PIF_CONTROL_POST+12($a0)
    sw      $t3,PIF_PHASE_EARLY($a0)
    jr      $ra
     sw     $v1,PIF_PHASE_READ_NEXT($a0)
    .balign 32
.Lend:
    .end accu_si_posted_phase_access
