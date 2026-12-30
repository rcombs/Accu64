#include "ifetch_count_reset_layout.h"
#include "ifetch_sp_copy_layout.h"
#include "ifetch_sp_train_layout.h"
#include "ifetch_sp_incoming_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.ifetch_sp_incoming,"a",@progbits
    .balign 32
    .globl sip_body, sip_body_end, sip_operations
sip_body:
    /* Keep the unrolled SML1 slot geometry. s2 is prepared in the
       cached caller before the final RAM primer and phase gate. */
    mfc0    $v1,$9
    move    $t2,$s2
    ori     $s4,$zero,SIP_SENTINEL
    ori     $a1,$zero,SCR_TAG
    .rept SIP_BEFORE-4
    or      $t8,$s6,$zero
    .endr
    mfc0    $t9,$9
    .rept SIP_AFTER-SIP_BEFORE-1
    or      $t8,$s6,$zero
    .endr
    mfc0    $a2,$9
    .rept SIP_TERMINAL-SIP_AFTER-1
    or      $t8,$s6,$zero
    .endr
    mfc0    $a3,$9
    sync
    .rept 8
    nop
    .endr
    mfc0    $v0,$9
    jr      $ra
     nop
sip_body_end:
sip_operations:
    sw      $s6,SIP_DEST($t2)
    lw      $s4,SIP_SOURCE($t2)
    lw      $s2,SCR_EARLY($s0)
    .set pop
