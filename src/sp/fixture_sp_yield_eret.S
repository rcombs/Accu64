#include "sp_yield_eret_layout.h"
#include "rsp/rsp_cpu_yield_layout.h"
#include "rsp/rsp_cpu_yield_worker.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_sye_handler, accu_sye_handler_end, accu_sye_signal, accu_sye_eret
accu_sye_handler:
    /* The vector slot samples Count in k1. t4–t9 are handler-only. */
    lw      $t4,8($s5)
    andi    $t5,$t4,SYE_MI_VI
    beqz    $t5,.Lsp
     nop
    sw      $k1,SYE_VI_ENTRY($s0)
    mfc0    $t5,$14
    sw      $t5,SYE_VI_EPC($s0)
    sw      $t4,SYE_VI_MI($s0)
    sw      $zero,16($s6)
    sync
    lw      $t4,8($s5)
    sw      $t4,SYE_VI_ACK($s0)
    mtc0    $s2,$14
    mfc0    $t4,$9
    sw      $v0,0($a3)               /* RD_LEN or SP_STATUS write-zero sham. */
    sync
    mfc0    $t5,$9
    lw      $t6,16($s4)
    sw      $t4,SYE_DMA_LO($s0)
    sw      $t5,SYE_DMA_HI($s0)
    sw      $t6,SYE_SP_AT_SIG($s0)
    mfc0    $t4,$9
accu_sye_signal:
    sw      $a2,16($s4)
    sync
    mfc0    $t5,$9
    sw      $t4,SYE_SIG_LO($s0)
    sw      $t5,SYE_SIG_HI($s0)
    jr      $s7
     nop
    .rept SYE_TAIL_SLOTS
    nop
    .endr
.Ltail:
    mfc0    $t4,$9
    sw      $t4,SYE_EXIT_COUNT($s0)
accu_sye_eret:
    eret
     nop

.Lsp:
    sw      $k1,SYE_SP_ENTRY($s0)
    sw      $t4,SYE_SP_MI($s0)
    sw      $a0,SYE_SP_MARKERS($s0)
    mfc0    $t5,$14
    mfc0    $t6,$13
    mfc0    $t7,$12
    sw      $t5,SYE_SP_EPC($s0)
    sw      $t6,SYE_SP_CAUSE($s0)
    sw      $t7,SYE_SP_SR($s0)
    ori     $t6,$zero,8              /* Clear SP interrupt. */
    mfc0    $t5,$9
    sw      $t6,16($s4)
    sync
    mfc0    $t6,$9
    lw      $t7,8($s5)
    lw      $t8,SYE_SP_ACK_HI($s0)
    sw      $t5,SYE_SP_ACK_LO($s0)
    sw      $t6,SYE_SP_ACK_HI($s0)
    sw      $t7,SYE_SP_ACK_MI($s0)
    beqz    $t8,1f
     nop
    ori     $t5,$zero,4
    sw      $t5,SYE_STOP($s0)
1:  mfc0    $t5,$9
    sw      $t5,SYE_SP_ERET($s0)
    eret
     nop
    .balign 32,0
accu_sye_handler_end:

    .globl accu_sye_runner, accu_sye_runner_end, accu_sye_release, accu_sye_vi_return
    .globl accu_sye_mtc0, accu_sye_ie_markers, accu_sye_ie_markers_end
    .globl accu_sye_vi_markers, accu_sye_vi_markers_end
accu_sye_runner:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    move    $s0,$a0
    move    $s1,$a1
    move    $s3,$ra
    lui     $s4,0xa404
    lui     $s5,0xa430
    lui     $s6,0xa440
    lw      $a1,SYE_MODE($s0)
    lw      $t0,SYE_SLOTS($s0)
    li      $s7,VHC_HANDLER+( .Ltail-accu_sye_handler )
    sll     $t0,$t0,2
    subu    $s7,$s7,$t0
    li      $t0,VHC_HANDLER
    addiu   $t1,$t0,accu_sye_handler_end-accu_sye_handler
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    li      $t0,VHC_RUNNER
    addiu   $t1,$t0,accu_sye_runner_end-accu_sye_runner
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    lui     $t0,0x8000
    cache   0x14,0x180($t0)
    move    $t0,$s0
3:  lw      $t1,0($t0)
    addiu   $t0,$t0,16
    subu    $t1,$t0,$s0
    sltiu   $t1,$t1,SYE_LIVE_BYTES
    bnez    $t1,3b
     nop

    bal     .Laddresses
     nop
.Laddresses:
    addiu   $s2,$ra,accu_sye_vi_return-.Laddresses
    addiu   $t0,$a1,-SYE_RAW_MI
    sltiu   $t0,$t0,2
    beqz    $t0,.Lobserver
     nop
    addiu   $s2,$ra,.Lraw-.Laddresses
.Lobserver:
    ori     $a2,$zero,0x400
    xori    $t0,$a1,SYE_VI_CONTROL
    bnez    $t0,1f
     nop
    move    $a2,$zero
1:
    lw      $t0,SYE_DMA($s0)
    addiu   $a3,$s4,16
    beqz    $t0,.Lbeam_setup
     move   $v0,$zero
    addiu   $a3,$s4,8
    ori     $v0,$zero,SYE_DMA_BYTES-1

.Lbeam_setup:
    move    $a0,$zero
    move    $t3,$zero
    li      $v1,VHC_EDGE_LIMIT
    mfc0    $t4,$9
    mfc0    $t0,$9
    lw      $t1,16($s6)
.Lbeam:
    mfc0    $t2,$9
    lw      $t5,16($s6)
    mfc0    $t6,$9
    andi    $t7,$t1,0x3fe
    xori    $t7,$t7,SYE_ANCHOR-2
    bnez    $t7,.Lnext_beam
     andi   $t7,$t5,0x3fe
    xori    $t7,$t7,SYE_ANCHOR
    beqz    $t7,.Lanchor
     nop
.Lnext_beam:
    subu    $t7,$t6,$t4
    sltu    $t7,$t7,$v1
    move    $t1,$t5
    bnez    $t7,.Lbeam
     move   $t0,$t2
    b       .Lfail
     ori    $t0,$zero,1
.Lanchor:
    sw      $t1,SYE_PRIOR_BEAM($s0)
    sw      $t5,SYE_BEAM($s0)
    sw      $t0,SYE_BEAM_LO($s0)
    sw      $t6,SYE_BEAM_HI($s0)
    addiu   $v1,$t6,SYE_LIMIT
    addiu   $t1,$t6,SYE_RELEASE_AGE
    sltiu   $t2,$a1,SYE_IE_PENDING
    beqz    $t2,.Lwait_release
     ori    $t0,$s1,1
    mtc0    $t0,$12
    nop
    nop
    nop
.Lwait_release:
    mfc0    $t0,$9
    subu    $t0,$t0,$t1
    bltz    $t0,.Lwait_release
     ori    $t2,$zero,1
    mfc0    $t0,$9
accu_sye_release:
    sw      $t2,16($s4)
    sync
    mfc0    $t1,$9
    sw      $t0,SYE_RELEASE_LO($s0)
    sw      $t1,SYE_RELEASE_HI($s0)
    sltiu   $t0,$a1,SYE_IE_PENDING
    bnez    $t0,.Lwait_vi
     xori   $t0,$a1,SYE_IE_PENDING
    bnez    $t0,.Lunmask
     nop
.Lwait_pending:
    lw      $t0,8($s5)
    andi    $t0,$t0,SYE_MI_SP
    bnez    $t0,.Lunmask
     mfc0   $t0,$9
    subu    $t0,$t0,$v1
    bltz    $t0,.Lwait_pending
     nop
    b       .Lfail
     ori    $t0,$zero,2

.Lwait_vi:
    mfc0    $t0,$9
    subu    $t0,$t0,$v1
    bltz    $t0,.Lwait_vi
     nop
    b       .Lfail
     ori    $t0,$zero,2

    /* The pending, early and dry unmask controls use this same MTC0
       and straight-line marker sequence. Each ORI adds a unique bit. */
    .balign 32
.Lunmask:
    mfc0    $t0,$12
    lw      $t1,8($s5)
    sw      $t0,SYE_IE_SR($s0)
    sw      $t1,SYE_IE_MI($s0)
    ori     $t1,$s1,1
    mfc0    $t2,$9
    sw      $t2,SYE_IE_OPEN($s0)
accu_sye_mtc0:
    mtc0    $t1,$12
accu_sye_ie_markers:
    ori     $a0,$a0,1
    ori     $a0,$a0,2
    ori     $a0,$a0,4
    ori     $a0,$a0,8
    ori     $a0,$a0,16
    ori     $a0,$a0,32
    ori     $a0,$a0,64
    ori     $a0,$a0,128
accu_sye_ie_markers_end:
    mfc0    $t3,$9
    b       .Lmarker_done
     nop

    .balign 32
accu_sye_vi_return:
    mfc0    $t3,$9
accu_sye_vi_markers:
    ori     $a0,$a0,1
    ori     $a0,$a0,2
    ori     $a0,$a0,4
    ori     $a0,$a0,8
    ori     $a0,$a0,16
    ori     $a0,$a0,32
    ori     $a0,$a0,64
    ori     $a0,$a0,128
accu_sye_vi_markers_end:
.Lmarker_done:
    mfc0    $t0,$9
    sw      $t3,SYE_FIRST_RETURN($s0)
    sw      $a0,SYE_MARKERS($s0)
    sw      $t0,SYE_MARKER_CLOSE($s0)
    xori    $t0,$a1,SYE_VI_CONTROL
    beqz    $t0,.Ldone
     xori   $t0,$a1,SYE_IE_DRY
    beqz    $t0,.Ldone
     nop
.Lwait_sp:
    lw      $t0,SYE_SP_ENTRY($s0)
    bnez    $t0,.Ldone
     mfc0   $t0,$9
    subu    $t0,$t0,$v1
    bltz    $t0,.Lwait_sp
     nop
    b       .Lfail
     ori    $t0,$zero,3

.Lraw:
    lw      $t2,SYE_SIG_LO($s0)
    addiu   $t1,$s5,8
    xori    $t0,$a1,SYE_RAW_MI
    beqz    $t0,.Lpoll
     nop
    addiu   $t1,$s4,16
.Lpoll:
    mfc0    $t0,$9
    lw      $t3,0($t1)
    mfc0    $t4,$9
    andi    $t5,$t3,1
    bnez    $t5,.Lpositive
     nop
    move    $t2,$t0
    subu    $t0,$t4,$v1
    bltz    $t0,.Lpoll
     nop
    b       .Lfail
     ori    $t0,$zero,3
.Lpositive:
    sw      $t2,SYE_RAW_CLEAR($s0)
    sw      $t0,SYE_RAW_LO($s0)
    sw      $t4,SYE_RAW_HI($s0)
    sw      $t3,SYE_RAW_WORD($s0)
.Ldone:
    ori     $t0,$zero,1
    sw      $t0,SYE_DONE($s0)
    b       .Lexit
     nop
.Lfail:
    sw      $t0,SYE_STOP($s0)
.Lexit:
    mtc0    $s1,$12
    nop
    nop
    nop
    move    $ra,$s3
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
    .balign 32,0
accu_sye_runner_end:

    .balign 16
    .globl accu_sye_worker, accu_sye_worker_end, accu_sye_worker_stop, accu_sye_worker_poll
accu_sye_worker:
    cpu_yield_worker accu_sye_worker_poll, accu_sye_worker_stop
accu_sye_worker_end:
    .set pop
