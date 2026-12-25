#include "ifetch_younger_refill_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.ifetch_younger_refill,"a",@progbits
    .balign 32
    .globl yrf_runner

    .macro yrf_tags output
    li      $t0,YRF_BODY
    addiu   $t1,$t0,YRF_BODY_BYTES
    addiu   $t2,$s0,\output
1:  cache   0x04,0($t0)
    addiu   $t0,$t0,YRF_LINE_BYTES
    mfc0    $t4,$28
    addiu   $t2,$t2,4
    bne     $t0,$t1,1b
     sw     $t4,-4($t2)
    .endm

yrf_runner:
    /* a0 is the live record, a1 the first fill address, a2 the DPC
       origin and a3 the requested phase. No stack access is timed. */
    sd      $ra,YRF_SAVED($a0)
    sd      $s0,YRF_SAVED+8($a0)
    sd      $s1,YRF_SAVED+16($a0)
    sd      $s2,YRF_SAVED+24($a0)
    sd      $s3,YRF_SAVED+32($a0)
    sd      $s4,YRF_SAVED+40($a0)
    sd      $s5,YRF_SAVED+48($a0)
    sd      $s6,YRF_SAVED+56($a0)
    move    $s0,$a0
    lw      $s3,YRF_SEED($s0)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,YRF_TAGLO($s0)
    sw      $t1,YRF_TAGHI($s0)

    li      $t0,YRF_RUNNER
    addiu   $t1,$t0,YRF_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,YRF_LINE_BYTES
    bne     $t0,$t1,1b
     nop

    li      $s1,YRF_BODY
    addiu   $t1,$s1,YRF_BODY_BYTES
    move    $t0,$s1
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,YRF_LINE_BYTES
    bne     $t0,$t1,2b
     nop
    /* Both arms perform the same two fills. Only the last tag survives. */
    xori    $t0,$a1,YRF_ALIAS_DELTA
    cache   0x14,0($a1)
    cache   0x14,0($t0)
    sync
    yrf_tags YRF_PRE
    sync

    sru_refresh_poll
    move    $s4,$v0
    move    $s5,$t7
    beqz    $v1,.Lrestore
     lw     $s2,16($t9)
    /* Open the fixed page after the two tag-ordering fills. The prime
       is the last data access until the warmed caller closes. */
    li      $t0,YRF_PRIME | 0x20000000
    lw      $s6,0($t0)
    or      $s6,$s6,$zero
    addiu   $t2,$s5,YRF_AGE
3:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,3b
     nop
    lui     $t9,YRF_RUNNER>>16
    ori     $t9,$t9,(YRF_RUNNER & 0xffff)+(.Lgate-yrf_runner)+20
    accu_count_phase_jump $a2

    .balign 32
.Lgate:
    .rept 5
    nop
    .endr
    b       .Lopen
     nop
.Lopen:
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
    jalr    $s1
     nop
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9

    sw      $t3,YRF_STAMPS+0($s0)
    sw      $t4,YRF_STAMPS+4($s0)
    sw      $t5,YRF_STAMPS+8($s0)
    sw      $t6,YRF_STAMPS+12($s0)
    sw      $t7,YRF_STAMPS+16($s0)
    sw      $t8,YRF_STAMPS+20($s0)
    sw      $s4,YRF_EDGE($s0)
    sw      $s5,YRF_EDGE+4($s0)
    sw      $s2,YRF_RI($s0)
    sw      $s6,YRF_PRIMED($s0)
    sw      $v0,YRF_MARKER($s0)
    lui     $t0,0xa470
    lw      $t1,16($t0)
    sw      $t1,YRF_RI+4($s0)
    lui     $t0,0xa440
    lw      $t1,0($t0)
    sw      $t1,YRF_VI($s0)
    yrf_tags YRF_POST
    ori     $t1,$zero,1
    sw      $t1,YRF_DONE($s0)
.Lrestore:
    lw      $t0,YRF_TAGLO($s0)
    lw      $t1,YRF_TAGHI($s0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    move    $t0,$s0
    ld      $ra,YRF_SAVED($t0)
    ld      $s0,YRF_SAVED+8($t0)
    ld      $s1,YRF_SAVED+16($t0)
    ld      $s2,YRF_SAVED+24($t0)
    ld      $s3,YRF_SAVED+32($t0)
    ld      $s4,YRF_SAVED+40($t0)
    ld      $s5,YRF_SAVED+48($t0)
    ld      $s6,YRF_SAVED+56($t0)
    jr      $ra
     nop
    .org yrf_runner+YRF_CODE_BYTES

    .balign 32
    .globl yrf_body, yrf_write
yrf_body:
    /* A single NOP through the first three lines can become MTC0.
       Everything after that word is consecutive through the refill. */
    .rept (YRF_LINES-1)*YRF_LINE_BYTES/4
    nop
    .endr
    ori     $v0,$zero,YRF_MARK
    .rept 5
    nop
    .endr
    jr      $ra
     nop
    .org yrf_body+YRF_BODY_BYTES
yrf_write:
    mtc0    $s3,$9
    .set pop
