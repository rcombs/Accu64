#include "absent_load_pause_layout.h"
#include "cpu/count_phase_gate.inc"

    .section .rodata.absent_load_pause,"a",@progbits
    .set noreorder
    .balign 32
    .globl alp_runner
alp_runner:
    /* a0=sample, a1=DPC origin, a2=installed runner, a3=opening phase.
       Prefill the whole cached caller after the refresh setup. Neither
       the measured path nor the phase gate uses memory for live data. */
    lw      $v0,ALP_GATE($a0)
    .set offset,0
    .rept ALP_RUNNER_BYTES / 32
    cache   0x14,offset($a2)
    .set offset,offset+32
    .endr
    sync
    addiu   $t9,$a2,.Lrunway-alp_runner+20
    move    $t8,$ra
1:  mfc0    $t0,$9
    subu    $t0,$t0,$v0
    bltz    $t0,1b
     nop
    accu_count_phase_jump $a1
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lopen
     nop

    .balign 32
.Lopen:
    /* The warmed branch target reaches the first Count tap two clocks
       earlier on this caller. Keep the same phase at the actual tap. */
    nop
    nop
    mfc0    $a1,$9
    lui     $t9,%hi(ALP_CODE)
    lui     $a2,%hi(ALP_ABSENT)
    mfc0    $a3,$9
    addiu   $t9,$t9,%lo(ALP_CODE)
    addiu   $a2,$a2,%lo(ALP_ABSENT)
    mfc0    $v1,$9
    jalr    $t9
     nop
    mfc0    $t2,$9
    nop
    nop
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    sw      $a1,ALP_OPEN($a0)
    sw      $a3,ALP_OPEN+4($a0)
    sw      $v1,ALP_OPEN+8($a0)
    sw      $t2,ALP_CLOSE($a0)
    sw      $t3,ALP_CLOSE+4($a0)
    sw      $t4,ALP_CLOSE+8($a0)
    sw      $t0,ALP_WORDS($a0)
    sw      $t1,ALP_WORDS+4($a0)
    jr      $t8
     sw     $v0,ALP_CHECKSUM($a0)
    .org alp_runner + ALP_RUNNER_BYTES

    /* VR4300 UM §4.6.5: an immediate use can interlock behind a load.
       Keep the independent slots, two LW PCs and return path fixed
       while moving the ALU use from slot one to slot four. Each branch
       pair uses exactly the same not-taken branch PCs and delay slots. */
    .macro body name,near,branch
    .globl \name
\name:
    ori     $v0,$zero,0x749
    lw      $t0,0($a2)
    .if \branch == 1
    bne     $t0,$zero,9f
    .elseif \branch == 2
    bne     $zero,$zero,9f
    .elseif \near
    addu    $v0,$v0,$t0
    .else
    addu    $v0,$v0,$zero
    .endif
     addiu  $v0,$v0,23
    xori    $v0,$v0,0x31a2
    .if !\branch && !\near
    addu    $v0,$v0,$t0
    .else
    addu    $v0,$v0,$zero
    .endif
    bne     $zero,$zero,9f
     addiu  $v0,$v0,7
    lw      $t1,0($a2)
    nop
    jr      $ra
     nop
9:  jr      $ra
     addiu  $v0,$zero,-1
    .endm

    body alp_alu_adjacent,1,0
    .globl alp_body_end
alp_body_end:
    body alp_alu_fourth,0,0
    body alp_branch_dependent,0,1
    body alp_branch_independent,0,2

    .globl alp_sham
alp_sham:
    addu    $t0,$zero,$zero
    addu    $t1,$zero,$zero
