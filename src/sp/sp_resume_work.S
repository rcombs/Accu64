#include "sp_resume.h"

    .set noreorder
    .text
    .balign 1024
    .globl accu_sp_resume_warm, accu_sp_resume_work, accu_sp_resume_gate, accu_sp_resume_continue
    .ent accu_sp_resume_warm
accu_sp_resume_warm:
    /* Warm the worker, the handler and its vector before raising MI.SP. */
    lui     $t0,%hi(accu_sp_resume_warm)
    addiu   $t0,$t0,%lo(accu_sp_resume_warm)
    lui     $t1,%hi(accu_sp_resume_work_end)
    addiu   $t1,$t1,%lo(accu_sp_resume_work_end)
0:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,0b
     nop
    lui     $t0,0x8000
    cache   0x14,0x180($t0)
    sync
    jr      $ra
     nop
    .end accu_sp_resume_warm

    .ent accu_sp_resume_work
accu_sp_resume_work:
    mfc0    $t0,$9
    ori     $t1,$zero,4096
    sw      $t0,SP_RESUME_ENABLE($a0)
accu_sp_resume_gate:
    mtc0    $a1,$12
    nop
    nop
    nop
1:
    lw      $t0,SP_RESUME_DELIVERED($a0)
    bnez    $t0,accu_sp_resume_continue
     addiu  $t1,$t1,-1
    bnez    $t1,1b
     nop
    mtc0    $a2,$12
    nop
    nop
    jr      $ra
     move   $v0,$zero

accu_sp_resume_continue:
    mfc0    $t8,$9
    mtc0    $a2,$12
    nop
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    ori     $t0,$zero,SP_RESUME_ROUNDS
    move    $v0,$zero
2:
    move    $t1,$a3
    ori     $t2,$zero,SP_RESUME_LINES
3:
    lw      $t3,0($t1)
    addiu   $t1,$t1,16
    addiu   $t2,$t2,-1
    bnez    $t2,3b
     addu   $v0,$v0,$t3
    addiu   $t0,$t0,-1
    bnez    $t0,2b
     nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    sw      $t8,SP_RESUME_CONTINUE($a0)
    sw      $t6,SP_RESUME_BEGIN($a0)
    sw      $t7,SP_RESUME_BEGIN_PHASE($a0)
    sw      $t4,SP_RESUME_END($a0)
    sw      $t5,SP_RESUME_END_PHASE($a0)
    jr      $ra
     nop
    .end accu_sp_resume_work

    .balign 32
    .globl accu_sp_resume_ip2
    .ent accu_sp_resume_ip2
accu_sp_resume_ip2:
    /* A0 still points to the gate record. The gate enables only MI.SP.
       Preserve every interrupted GPR except the reserved kernel registers. */
    mfc0    $k0,$13
    lui     $k1,0xa430
    andi    $k0,$k0,0x47c
    xori    $k0,$k0,0x400
    bnez    $k0,4f
     nop
    lw      $k0,8($k1)
    andi    $k0,$k0,1
    beqz    $k0,4f
     nop
    mfc0    $k0,$9
    mfc0    $k1,$14
    sw      $k0,SP_RESUME_IRQ_ENTRY($a0)
    sw      $k1,SP_RESUME_EPC($a0)
    mfc0    $k0,$9
    lui     $k1,0xa404
    sw      $k0,SP_RESUME_ACK_LO($a0)
    ori     $k0,$zero,8
    sw      $k0,16($k1)
    sync
    lui     $k1,0xa430
    lw      $k0,8($k1)
    sw      $k0,SP_RESUME_ACK_MI($a0)
    mfc0    $k0,$9
    lw      $k1,SP_RESUME_DELIVERED($a0)
    sw      $k0,SP_RESUME_ACK_HI($a0)
    addiu   $k1,$k1,1
    sw      $k1,SP_RESUME_DELIVERED($a0)
    eret
     nop
4:
    j       inthandler
     nop
    .end accu_sp_resume_ip2
    .balign 32
accu_sp_resume_work_end:
    /* An oversized worker would overlap the exception vector's cache line. */
    .org accu_sp_resume_warm + 0x180
