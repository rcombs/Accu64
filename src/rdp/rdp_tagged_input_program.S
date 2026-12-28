#include "rdp_tagged_input.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.rti_cpu,"a",@progbits
    .balign 32
    .globl accu_rti_image, accu_rti_end, accu_rti_open, accu_rti_dp, accu_rti_sp, accu_rti_tap
accu_rti_image:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    lw      $s0,RTI_PLAN_EVENTS($a0)
    lw      $s1,RTI_PLAN_EVENTS+4($a0)
    lw      $s2,RTI_PLAN_EVENTS+8($a0)
    lw      $s3,RTI_PLAN_END($a0)
    lw      $s4,RTI_PLAN_ORIGIN($a0)
    lw      $a3,RTI_PLAN_PHASE($a0)
    lw      $s5,RTI_PLAN_PRIME($a0)
    lw      $s6,RTI_PLAN_TAP($a0)
    move    $s7,$a2
    addiu   $t0,$a2,accu_rti_end-accu_rti_image
1:
    cache   0x14,0($a2)
    addiu   $a2,$a2,32
    bne     $a2,$t0,1b
     nop
    sru_refresh_poll
    beqz    $v1,.Lexit
     nop
    sw      $v0,RTI_RI_LO($a1)
    sw      $t7,RTI_RI_HI($a1)
    lw      $t0,16($t9)
    sw      $t0,RTI_RI($a1)
    addiu   $t7,$t7,250
.Lrefresh:
    mfc0    $v0,$9
    nop
    subu    $v0,$v0,$t7
    bltz    $v0,.Lrefresh
     nop
    /* Count runs at half PClock (VR4300 manual §6.3.3). The
       independent prime is the final CPU RAM access before the gate. */
    lw      $s5,0($s5)
    addiu   $t9,$s7,.Lrunway-accu_rti_image+20
    accu_count_phase_jump $s4
.Lrunway:
    .rept 5
    nop
    .endr
    b       accu_rti_open
     nop

    .balign 32
accu_rti_open:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    ori     $k0,$zero,3
    move    $a2,$zero
    move    $t7,$zero
    move    $t8,$zero
.Ldispatch:
    /* Preloaded schedule words hold a Count age and event ID. Both
       launch orders visit the same END, WR_LEN and observation PCs. */
    srl     $a0,$s0,2
    addu    $a0,$a0,$t2
.Lwait:
    mfc0    $v0,$9
    nop
    subu    $v0,$v0,$a0
    bltz    $v0,.Lwait
     nop
    andi    $v1,$s0,3
    beqz    $v1,.Ldp
     lui    $a0,0xa410
    addiu   $v1,$v1,-RTI_SP
    beqz    $v1,.Lsp
     lui    $a0,0xa404
    beqz    $s6,.Lnext
     nop
    mfc0    $t7,$9
accu_rti_tap:
    lw      $a2,0($s6)
    or      $a2,$a2,$zero
    b       .Lnext
     mfc0   $t8,$9
.Ldp:
    mfc0    $t3,$9
accu_rti_dp:
    sw      $s3,4($a0)
    sync
    b       .Lnext
     mfc0   $t4,$9
.Lsp:
    ori     $v0,$zero,7
    mfc0    $t5,$9
accu_rti_sp:
    sw      $v0,12($a0)          /* Patched to NOP for writer-off controls. */
    sync
    b       .Lnext
     mfc0   $t6,$9
.Lnext:
    addiu   $k0,$k0,-1
    move    $s0,$s1
    bnez    $k0,.Ldispatch
     move   $s1,$s2

    /* A sparse observation must leave no record stores behind it
       until the whole measured RDP interval has finished. */
    addiu   $a0,$t4,RTI_CLOSE
.Lclose:
    mfc0    $v0,$9
    nop
    subu    $v0,$v0,$a0
    bltz    $v0,.Lclose
     nop
    sw      $t0,RTI_OPEN($a1)
    sw      $t1,RTI_OPEN+4($a1)
    sw      $t2,RTI_OPEN+8($a1)
    sw      $t3,RTI_DP_LO($a1)
    sw      $t4,RTI_DP_HI($a1)
    sw      $t5,RTI_SP_LO($a1)
    sw      $t6,RTI_SP_HI($a1)
    sw      $t7,RTI_TAP_LO($a1)
    sw      $t8,RTI_TAP_HI($a1)
    sw      $a2,RTI_TAP_VALUE($a1)
    sw      $s5,RTI_PRIME_VALUE($a1)
.Lexit:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .balign 32
accu_rti_end:
    .set pop
