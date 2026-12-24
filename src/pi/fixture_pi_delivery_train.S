#include "pi_delivery_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.128.pi_delivery,"a",@progbits
    .balign 32
    .globl pdt_handler, pdt_handler_end, pdt_runner, pdt_runner_end
    .globl pdt_offer, pdt_spin, pdt_spin_end, pdt_resume, pdt_cause_poll
    .globl pdt_length_slot, pdt_length_record, pdt_chunk_limit
    .globl pdt_runner_prefill, pdt_beam_poll, pdt_open_wait
    .globl pdt_compare_end, pdt_compare_prefill, pdt_compare_branch, pdt_compare_open
    .globl pde_tap_start, pde_tap_age, pde_tap_end, pde_tap_prefill, pde_tap_branch
    .globl pdt_spin_setup
    .globl pdt_issue, pdt_restart, psa_restart_return, psa_end, psa_prefill
    .globl pfa_pad_slot

#include "vi/vi_irq_context.inc"

    /* Both paths recognize the same raw source and issue the same PI ACK.
       The first Count read at the general vector and the ERET stamps
       bracket the exception path (VR4300 UM §6.4.18 and ERET). */
    .macro service_pi
    lui     $t3,0xa430
    mfc0    $t0,$9
    lw      $t1,8($t3)
    mfc0    $t2,$9
    sw      $t0,PDT_MI_LO($s0)
    sw      $t1,PDT_MI($s0)
    sw      $t2,PDT_MI_HI($s0)
    lw      $t1,16($s3)
    sw      $t1,PDT_IRQ_PI($s0)
    ori     $t1,$zero,2
    mfc0    $t0,$9
    sw      $t1,16($s3)
    mfc0    $t2,$9
    sync
    sw      $t0,PDT_ACK_LO($s0)
    sw      $t2,PDT_ACK_HI($s0)
    mfc0    $t0,$9
    lw      $t1,8($t3)
    mfc0    $t2,$9
    sw      $t0,PDT_CLEAR_LO($s0)
    sw      $t1,PDT_CLEAR_MI($s0)
    sw      $t2,PDT_CLEAR_HI($s0)
    .endm

pdt_handler:
    sw      $k1,PDT_ENTRY($s0)
    context sd
    mfc0    $k1,$9
    sw      $k1,PDT_CONTEXT($s0)
    mfc0    $t0,$14
    mfc0    $t1,$13
    mfc0    $t2,$12
    sw      $t0,PDT_EPC($s0)
    sw      $t1,PDT_CAUSE($s0)
    sw      $t2,PDT_ENTRY_SR($s0)
    service_pi
    /* Prevent repeated delivery if the measured ACK fails. */
    andi    $t1,$t1,0x10
    beqz    $t1,1f
     nop
    mfc0    $t0,$12
    addiu   $t1,$zero,-2
    and     $t0,$t0,$t1
    mtc0    $t0,$12
    nop
1:  mtc0    $s5,$14
    context ld
    mfc0    $k1,$9
    sw      $k1,PDT_ERET($s0)
    eret
     nop
    .balign 32,0
pdt_handler_end:

    .macro tags iout,dout
    li      $t0,PDT_HANDLER
    cache   0x04,0($t0)
    nop
    mfc0    $t1,$28
    sw      $t1,\iout($s4)
    addiu   $t2,$t0,pdt_handler_end-pdt_handler-32
    cache   0x04,0($t2)
    nop
    mfc0    $t1,$28
    sw      $t1,\iout+4($s4)
    cache   0x05,0($sp)
    nop
    mfc0    $t1,$28
    sw      $t1,\dout($s4)
    cache   0x05,PDT_FRAME_BYTES-16($sp)
    nop
    mfc0    $t1,$28
    sw      $t1,\dout+4($s4)
    .endm

pdt_runner:
    move    $t0,$sp
    li      $sp,PDT_CALL_STACK-96
    sd      $t0,0($sp)
    sd      $ra,8($sp)
    sd      $s0,16($sp)
    sd      $s1,24($sp)
    sd      $s2,32($sp)
    sd      $s3,40($sp)
    sd      $s4,48($sp)
    sd      $s5,56($sp)
    sd      $s6,64($sp)
    sd      $s7,72($sp)
    sd      $fp,80($sp)
    li      $sp,PDT_FRAME
    move    $s4,$a0
    move    $s6,$a1
    lui     $s3,0xa460
    lw      $s1,PDT_SOURCE($s4)
    li      $s2,PDT_DEST
    addiu   $s0,$s4,PDT_ROWS
    bal     .Lpc
     nop
.Lpc:
    addiu   $s5,$ra,pdt_resume-.Lpc
    li      $t0,PDT_RUNNER
pdt_runner_prefill:
    addiu   $t1,$t0,pdt_runner_end-pdt_runner
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    li      $t0,0x80000180
    cache   0x14,0($t0)
    li      $t0,PDT_HANDLER
    addiu   $t1,$t0,pdt_handler_end-pdt_handler
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    addiu   $t1,$a2,pdt_handler_end-pdt_handler
3:  cache   0x14,0($a2)
    addiu   $a2,$a2,32
    bne     $a2,$t1,3b
     nop
    move    $t0,$s4
    addiu   $t1,$s4,PDT_LIVE_BYTES
4:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,4b
     nop
    move    $t0,$sp
    addiu   $t1,$sp,PDT_FRAME_BYTES
5:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,5b
     nop
    li      $t2,PDT_MARK
    addiu   $t1,$a3,PDT_FRAME_BYTES
6:  lw      $t0,0($a3)
    sw      $t2,8($a3)
    addiu   $a3,$a3,16
    bne     $a3,$t1,6b
     nop
    sync
    li      $t0,(PDT_D_ALIAS | 0x20000000)
    lw      $t1,8($t0)
    lw      $t2,PDT_FRAME_BYTES-8($t0)
    sw      $t1,PDT_VICTIM_PRE($s4)
    sw      $t2,PDT_VICTIM_PRE+4($s4)
    tags PDT_I_PRE,PDT_D_PRE

    lui     $a0,0xa440
    lw      $a1,PDT_LINE($s4)
    mfc0    $t4,$9
    li      $t5,PDT_EDGE_LIMIT
    addu    $t5,$t4,$t5
    mfc0    $t0,$9
    lw      $t1,16($a0)
.Lfind:
pdt_beam_poll:
    mfc0    $t2,$9
    lw      $t3,16($a0)
    mfc0    $t4,$9
    andi    $t3,$t3,0x3fe
    andi    $t1,$t1,0x3fe
    addiu   $t6,$t1,2
    bne     $t6,$a1,.Lagain
     subu   $t7,$t4,$t5
    beq     $t3,$a1,.Ledge
     nop
.Lagain:
    move    $t0,$t2
    bltz    $t7,.Lfind
     move   $t1,$t3
    b       .Lfailure
     ori    $t0,$zero,1
.Ledge:
    sw      $t0,PDT_EDGE_LO($s4)
    sw      $t4,PDT_EDGE_HI($s4)
    sw      $t1,PDT_PRE_BEAM($s4)
    sw      $t3,PDT_BEAM($s4)
pdt_open_wait:
    addiu   $t4,$t4,PDT_OPEN
1:  mfc0    $t0,$9
    subu    $t1,$t0,$t4
    bltz    $t1,1b
     nop
    mtc0    $s6,$12
    nop
    nop
pfa_pad_slot:
    nop

pdt_issue:
    lui     $t0,0xa430
    lui     $t1,0xa440
    lw      $t2,8($t0)
    lw      $t3,16($s3)
    sw      $t2,PDT_START_MI($s0)
    sw      $t3,PDT_START_PI($s0)
    sw      $s2,0($s3)
    sw      $s1,4($s3)
    li      $t0,PDT_DEST + 3*4096
    bne     $s2,$t0,1f
pdt_length_slot:
     ori    $t7,$zero,4096
    ori     $t7,$zero,PDT_TAIL
1:
pdt_length_record:
    sw      $t7,PDT_BYTES_FIELD($s0)
    addiu   $t7,$t7,-1
    lw      $t0,16($t1)
    mfc0    $t2,$9
pdt_offer:
    sw      $t7,12($s3)
    mfc0    $t3,$9
    .globl pdt_offer_beam_after
pdt_offer_beam_after:
    lw      $t1,16($t1)
    sw      $t0,PDT_BEAM_LO($s0)
    sw      $t1,PDT_BEAM_HI($s0)
    sw      $t2,PDT_ISSUE_LO($s0)
    sw      $t3,PDT_ISSUE_HI($s0)
    ori     $s7,$zero,PDT_WAIT
    addu    $s7,$s7,$t3
pdt_spin_setup:
    move    $fp,$t3
.Lpdt_context:
    context seed
pdt_spin:
    mfc0    $k1,$9
    move    $k0,$zero          /* Patched to MFC0 Cause in the held control. */
    andi    $k0,$k0,0x400
    bnez    $k0,.Lheld
     nop
    subu    $k0,$k1,$s7
    bltz    $k0,pdt_spin
     move   $fp,$k1
pdt_spin_end:
    b       .Lfailure
     ori    $t0,$zero,2

.Lheld:
    mfc0    $t0,$9
    mfc0    $t1,$13
    sw      $fp,PDT_RAW_LO($s0)
    sw      $t0,PDT_RAW_HI($s0)
    sw      $t1,PDT_RAW_CAUSE($s0)
    service_pi
pdt_resume:
    mfc0    $k1,$9
    sw      $k1,PDT_RESUME($s0)
    mfc0    $k1,$12
    sw      $k1,PDT_EXIT_SR($s0)
    lw      $k1,PDT_RAW($s4)
    bnez    $k1,.Lnext
     move   $k0,$zero
    context check
    dsrl32  $k1,$k0,0
    or      $k0,$k0,$k1
    sw      $k0,PDT_REG_ERRORS($s0)
.Lnext:
    lw      $t0,0($s3)
    lw      $t1,4($s3)
    lw      $t2,16($s3)
    lui     $t3,0xa430
    lw      $t3,8($t3)
    sw      $t0,PDT_END_DRAM($s0)
    sw      $t1,PDT_END_CART($s0)
    sw      $t2,PDT_END_PI($s0)
    sw      $t3,PDT_END_MI($s0)
    lw      $t0,PDT_DONE($s4)
    addiu   $t0,$t0,1
    sw      $t0,PDT_DONE($s4)
    addiu   $s2,$s2,4096
    addiu   $s1,$s1,4096
pdt_chunk_limit:
    sltiu   $t0,$t0,PDT_CHUNKS
pdt_restart:
    bnez    $t0,pdt_issue
     addiu  $s0,$s0,PDT_ROW_BYTES
    b       .Lexit
     nop
.Lfailure:
    sw      $t0,PDT_STOP($s4)
.Lexit:
    addiu   $t0,$zero,-2
    and     $t0,$t0,$s6
    mtc0    $t0,$12
    nop
    nop
    nop
    tags PDT_I_POST,PDT_D_POST
    li      $t0,(PDT_D_ALIAS | 0x20000000)
    lw      $t1,8($t0)
    lw      $t2,PDT_FRAME_BYTES-8($t0)
    sw      $t1,PDT_VICTIM_POST($s4)
    sw      $t2,PDT_VICTIM_POST+4($s4)
    li      $sp,PDT_CALL_STACK-96
    ld      $t0,0($sp)
    ld      $ra,8($sp)
    ld      $s0,16($sp)
    ld      $s1,24($sp)
    ld      $s2,32($sp)
    ld      $s3,40($sp)
    ld      $s4,48($sp)
    ld      $s5,56($sp)
    ld      $s6,64($sp)
    ld      $s7,72($sp)
    ld      $fp,80($sp)
    jr      $ra
     move   $sp,$t0
    .balign 32,0
pdt_runner_end:

.Lpdv_compare:
    /* The preceding CURRENT line admits the arm. The VI compare edge
       itself is observed in Cause with only VI unmasked at MI. */
    addiu   $t6,$a1,-2
.Lpdv_prev:
    andi    $t7,$t3,0x3fe
    beq     $t7,$t6,.Lpdv_arm
     nop
    mfc0    $t2,$9
    lw      $t3,16($a0)
    subu    $t7,$t2,$t5
    bltz    $t7,.Lpdv_prev
     nop
    b       .Lfailure
     ori    $t0,$zero,1
.Lpdv_arm:
    move    $t1,$t6
    lui     $v0,0xa430
    ori     $t7,$zero,0x180    /* Clear PI mask, set VI mask. */
    sw      $t7,12($v0)
    sw      $zero,16($a0)
    sync
    mfc0    $t0,$9
.Lpdv_poll:
    mfc0    $t2,$9
    mfc0    $t7,$13
    andi    $t7,$t7,0x400
    bnez    $t7,.Lpdv_seen
     subu   $t7,$t2,$t5
    bltz    $t7,.Lpdv_poll
     move   $t0,$t2
    b       .Lpdv_restore
     move   $t3,$zero
.Lpdv_seen:
    mfc0    $t4,$9
    lw      $t3,16($a0)
    andi    $t3,$t3,0x3fe
.Lpdv_restore:
    ori     $t7,$zero,0x240    /* Restore the PDT1 PI-only mask. */
    sw      $zero,16($a0)
    sw      $t7,12($v0)
    sync
    beq     $t3,$a1,.Ledge
    .globl pdt_compare_observe
pdt_compare_observe:
     nop
    b       .Lfailure
     ori    $t0,$zero,1
    .balign 32,0
pdt_compare_end:

pdt_compare_prefill:
    addiu   $t1,$t0,pdt_compare_end-pdt_runner
pdt_compare_branch:
    .word   0x10000000 | (((.Lpdv_compare-pdt_beam_poll-4) >> 2) & 0xffff)
pdt_compare_open:
    addiu   $t4,$t4,PDT_OPEN + 12
pdt_cause_poll:
    mfc0    $k0,$13

    .balign 32,0
pde_tap_start:
    /* Optional separate visit. The branch replacing pdt_spin_setup
       reaches this code after the original WR_LEN and beam stamps.
       Sample one uncached word before entering the original Cause poll.
       The first context seed in the branch's delay slot is repeated
       harmlessly when the full register seed executes on return. */
    move    $fp,$t3
    li      $t1,0xa0000000 | (PDT_DEST + 252)
pde_tap_age:
    addiu   $t2,$t3,0
1:  mfc0    $t0,$9
    subu    $t4,$t0,$t2
    bltz    $t4,1b
     nop
    mfc0    $t0,$9
    lw      $t2,0($t1)
    mfc0    $t3,$9
    sw      $t0,PDE_TAP_LO($s4)
    sw      $t3,PDE_TAP_HI($s4)
    sw      $t2,PDE_TAP_WORD($s4)
    b       .Lpdt_context
     nop
    .balign 32,0
pde_tap_end:

pde_tap_prefill:
    addiu   $t1,$t0,pde_tap_end-pdt_runner
pde_tap_branch:
    .word   0x10000000 | (((pde_tap_start-pdt_spin_setup-4) >> 2) & 0xffff)

    /* Second-offer sweep. The original conditional restart branches
       directly to pdt_issue or enters the warmed end of this sled.
       The return branch and its delay slot contribute two cycles. */
    .balign 32,0
    .rept PSA_MAX_DELAY-2
    nop
    .endr
psa_restart_return:
    b       pdt_issue
     nop
    .balign 32,0
psa_end:
psa_prefill:
    addiu   $t1,$t0,psa_end-pdt_runner

    .balign 32,0
    .globl pdv_gate, pdv_gate_end
pdv_gate:
    /* a0: stamps; a1: VI_ORIGIN; a2: VI_V_START; a3: target halfline.
       Warm this separate setup image before observing the setup edge. */
    li      $t0,PDV_GATE
    addiu   $t1,$t0,pdv_gate_end-pdv_gate
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    lui     $t0,0xa440
    mfc0    $t2,$9
    lw      $t3,16($t0)
    li      $t4,PDT_EDGE_LIMIT
    addu    $t4,$t4,$t2
    andi    $t3,$t3,0x3fe
2:  mfc0    $t5,$9
    lw      $t6,16($t0)
    mfc0    $t7,$9
    andi    $t6,$t6,0x3fe
    subu    $t1,$t7,$t4
    bgez    $t1,5f
     addiu  $t1,$t3,2
    bne     $t1,$a3,3f
     nop
    beq     $t6,$a3,4f
     nop
3:  move    $t2,$t5
    b       2b
     move   $t3,$t6
4:  addiu   $t4,$t7,PDV_GATE_DELAY
6:  mfc0    $t1,$9
    subu    $t3,$t1,$t4
    bltz    $t3,6b
     nop
    mfc0    $t1,$9
    sw      $a1,4($t0)
    sw      $a2,40($t0)
    sync
    mfc0    $t5,$9
    lw      $t6,16($t0)
    sw      $t1,0($a0)
    sw      $t5,4($a0)
    sw      $t2,8($a0)
    sw      $t7,12($a0)
    sw      $t6,16($a0)
    jr      $ra
     ori    $v0,$zero,1
5:  jr      $ra
     move   $v0,$zero
    .balign 32,0
pdv_gate_end:

#include "pi_delivery_refresh_program.inc"
    .set pop
