#include "ifetch_count_reset_layout.h"
#include "ifetch_sp_dma_port_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set noreorder
    .set noat
    .section .rodata.ifetch_sp_dma_port,"a",@progbits
    .balign 32
    .globl sdp_runner, sdp_body, sdp_tail, sdp_load

    /* Same 3/5 opening and 3/3 closing used by SPO1. */
    .macro open first,second,third
    mfc0    \first,$9
    nop
    nop
    mfc0    \second,$9
    nop
    nop
    nop
    nop
    mfc0    \third,$9
    .endm

sdp_runner:
    sd      $ra,SDP_SAVED($a0)
    sd      $s1,SDP_SAVED+8($a0)
    sd      $s2,SDP_SAVED+16($a0)
    sd      $s3,SDP_SAVED+24($a0)
    sd      $s4,SDP_SAVED+32($a0)
    sd      $s5,SDP_SAVED+40($a0)
    sd      $s6,SDP_SAVED+48($a0)
    sd      $s7,SDP_SAVED+56($a0)
    li      $t0,SCR_RUNNER
    addiu   $t1,$t0,SDP_RUN_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    li      $t0,SCR_BODY
    addiu   $t1,$t0,SCR_BODY_BYTES
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    sru_refresh_poll
    beqz    $v1,.Lrestore
     lw     $s6,16($t9)
    sw      $v0,SDP_EDGE($a0)
    sw      $t7,SDP_EDGE+4($a0)
    sw      $s6,SDP_RI($a0)
    lw      $s1,SDP_COMMAND($a0)
    lw      $s2,SDP_VALUE($a0)
    lw      $s3,SDP_LEAD($a0)
    lw      $s7,SDP_DELAY($a0)
    addiu   $t2,$t7,SCR_AGE
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,1b
     nop
    lui     $t9,SCR_RUNNER>>16
    ori     $t9,$t9,(SCR_RUNNER & 0xffff)+(.Lgate-sdp_runner)+20
    accu_count_phase_jump $a2

    .balign 32
.Lgate:
    .rept 5
    nop
    .endr
    b       .Lanchor
     nop
.Lanchor:
    open    $s4,$s5,$s6
    bnez    $s7,.Ldelayed
     move   $t0,$zero
    sw      $s2,0($s1)
    mfc0    $t0,$9
    beqz    $s3,.Lopen
     nop
1:  addiu   $s3,$s3,-1
    bnez    $s3,1b
     nop
.Lopen:
    open    $t3,$t4,$t5
    jalr    $a1
     nop
    b       .Lclose
     nop
.Ldelayed:
    open    $t3,$t4,$t5
    jalr    $a1
     sw     $s2,0($s1)
    b       .Lclose
     nop
.Lclose:
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
    lui     $t9,0xa404
    mfc0    $t1,$9
    lw      $t2,24($t9)
    or      $t2,$t2,$zero
    mfc0    $t9,$9

    /* Spill after the first BUSY observation. RI is sampled in C
       only after the descriptor has drained. */
    sw      $s4,SDP_ANCHOR($a0)
    sw      $s5,SDP_ANCHOR+4($a0)
    sw      $s6,SDP_ANCHOR+8($a0)
    sw      $t3,SDP_OPEN($a0)
    sw      $t4,SDP_OPEN+4($a0)
    sw      $t5,SDP_OPEN+8($a0)
    sw      $t6,SDP_CLOSE($a0)
    sw      $t7,SDP_CLOSE+4($a0)
    sw      $t8,SDP_CLOSE+8($a0)
    sw      $t0,SDP_OFFER_AFTER($a0)
    sw      $v1,SDP_FIRST($a0)
    sw      $t1,SDP_BUSY($a0)
    sw      $t2,SDP_BUSY+4($a0)
    sw      $t9,SDP_BUSY+8($a0)
    sw      $v0,SDP_WORD($a0)
    sw      $a2,SDP_TAG($a0)
    ori     $t0,$zero,1
    sw      $t0,SDP_DONE($a0)
.Lrestore:
    ld      $ra,SDP_SAVED($a0)
    ld      $s1,SDP_SAVED+8($a0)
    ld      $s2,SDP_SAVED+16($a0)
    ld      $s3,SDP_SAVED+24($a0)
    ld      $s4,SDP_SAVED+32($a0)
    ld      $s5,SDP_SAVED+40($a0)
    ld      $s6,SDP_SAVED+48($a0)
    ld      $s7,SDP_SAVED+56($a0)
    jr      $ra
     nop
    .org sdp_runner+SDP_RUN_BYTES

sdp_body:
    mfc0    $v1,$9
    nop
    ori     $v0,$zero,SDP_MARKER
    nop
    .rept 20
    or      $v0,$v0,$zero
    .endr
sdp_tail:
    jr      $ra
     ori    $a2,$zero,SDP_LINK_TAG
sdp_load:
    lui     $t9,0xa400
    lw      $v0,SDP_LOCAL_LOAD($t9)
    or      $v0,$v0,$zero
