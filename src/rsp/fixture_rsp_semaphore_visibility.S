#include "rsp_vector_issue.h"

    .set noreorder
    .set mips3
    .set noat
    .section .rodata.accu64.after_scopes.final.119.rsp_semaphore_visibility,"a",@progbits
    .balign 32
    .globl accu_svw_cpu,accu_svw_cpu_end,accu_svw_spaced,accu_svw_adjacent,accu_svw_read
accu_svw_cpu:
    /* Inherit the RVP launch stamps and saved-register frame.
       s1 is the first uncached DMEM word, s2 its offered value. */
    ori     $v0,$zero,SVW_ABSENT
    mfc0    $t9,$9
    nop
    nop
    mfc0    $a0,$9
    nop
    nop
    mfc0    $a1,$9
    .org accu_svw_cpu+0x20
accu_svw_spaced:
    sw      $s2,0($s1)
    .org accu_svw_cpu+0xa0
    sw      $s2,8($s1)
    .org accu_svw_cpu+0x120
    sw      $s2,16($s1)
    .org accu_svw_cpu+0x1a0
    sw      $s2,SVW_MARK_SLOT($s1)
    .org accu_svw_cpu+0x210
    mfc0    $s4,$9
    nop
    nop
    mfc0    $s5,$9
    nop
    nop
    mfc0    $s6,$9
accu_svw_adjacent:
    sw      $s2,0($s1)
    sw      $s2,8($s1)
    sw      $s2,16($s1)
    sw      $s2,SVW_MARK_SLOT($s1)
accu_svw_read:
    lw      $v0,0($s3)
    or      $v0,$v0,$zero
    mfc0    $s7,$9
    nop
    nop
    mfc0    $fp,$9
    nop
    nop
    mfc0    $k0,$9

    /* Wait on Count before exporting. No device access can become
       an incumbent while either observer is still live. */
    addiu   $t3,$t8,512
1:  mfc0    $t0,$9
    subu    $t1,$t0,$t3
    bltz    $t1,1b
     nop
    sw      $t4,0($s0)
    sw      $t5,4($s0)
    sw      $t6,8($s0)
    sw      $t7,12($s0)
    sw      $t8,16($s0)
    sw      $t9,20($s0)
    sw      $a0,24($s0)
    sw      $a1,28($s0)
    sw      $s4,32($s0)
    sw      $s5,36($s0)
    sw      $s6,40($s0)
    sw      $s7,44($s0)
    sw      $fp,48($s0)
    sw      $k0,52($s0)
    sw      $v0,56($s0)
    sw      $t0,60($s0)
    sync
    ld      $ra,72($sp)
    ld      $fp,64($sp)
    ld      $s7,56($sp)
    ld      $s6,48($sp)
    ld      $s5,40($sp)
    ld      $s4,32($sp)
    ld      $s3,24($sp)
    ld      $s2,16($sp)
    ld      $s1,8($sp)
    ld      $s0,0($sp)
    move    $v0,$zero
    jr      $ra
     addiu  $sp,$sp,80
    .org accu_svw_cpu+SVW_BODY_BYTES
accu_svw_cpu_end:

    .balign 8
    .globl accu_svw_rsp,accu_svw_rsp_end,accu_svw_rsp_branch,accu_svw_rsp_slots,accu_svw_rsp_break
accu_svw_rsp:
    sw      $1,SVW_SAVED_R1($zero)
    sw      $2,SVW_SAVED_R2($zero)
    ori     $1,$zero,SVW_ABSENT
    ori     $2,$zero,SVW_ABSENT
accu_svw_rsp_branch:
    beq     $zero,$zero,accu_svw_rsp_slots
     nop
    .rept 192
    nop
    .endr
accu_svw_rsp_slots:
    lw      $1,SVW_DMEM+SVW_MARK_SLOT($zero)
    mfc0    $2,$7
    /* Both observers write independent registers. Hold the first
       consumer back in both orders and in the single-read controls. */
    nop
    nop
    nop
    nop
    sw      $1,SVW_RESULT($zero)
    sw      $2,SVW_RESULT+4($zero)
    lw      $1,SVW_SAVED_R1($zero)
    lw      $2,SVW_SAVED_R2($zero)
    nop
    nop
accu_svw_rsp_break:
    break
    nop
accu_svw_rsp_end:
