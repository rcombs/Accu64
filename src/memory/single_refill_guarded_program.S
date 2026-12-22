#include "single_refill_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.single_refill_image,"a",@progbits
    .balign 32
    .globl srg_image

    .macro tags instruction,data
    li      $t3,SRU_CODE+SRU_FIRST_I_LINE
    addiu   $t4,$t3,32*SRU_I_LINES
    addiu   $t5,$a1,\instruction
1:  cache   0x04,0($t3)
    addiu   $t3,$t3,32
    addiu   $t5,$t5,4
    mfc0    $t6,$28
    bne     $t3,$t4,1b
     sw     $t6,-4($t5)
    cache   0x05,0($a0)
    nop
    nop
    mfc0    $t6,$28
    sw      $t6,\data($a1)
    .endm

srg_image:
    addiu   $sp,$sp,-16
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    lw      $s0,SRU_EDGE($a1)
    lw      $s1,SRU_PRIME($a1)
    mfc0    $t8,$28
    mfc0    $t9,$29
    sw      $t8,SRU_SAVED_TAG($a1)
    sw      $t9,SRU_SAVED_TAG+4($a1)
    li      $t3,SRU_CODE
    addiu   $t4,$t3,SRU_CODE_BYTES
1:  cache   0x14,0($t3)
    addiu   $t3,$t3,32
    bne     $t3,$t4,1b
     nop
    lui     $t3,0xa470
    lw      $t4,16($t3)
    sw      $t4,SRU_RI($a1)
    /* A read makes the target resident and clean. The cold arm performs
       Hit Invalidate only on that line. The warm arm leaves it resident. */
    lw      $t3,0($a0)
    beqz    $a2,2f
     nop
    cache   0x11,0($a0)
2:  sync
    tags    SRU_IPRE,SRU_DPRE
    /* RI_REFRESH bank 0 -> 1. Keep the last zero's opening and the
       first one's close in registers through the scored window. */
    sru_refresh_poll
    move    $a2,$t7
    /* The selected uncached prime changes the last RDRAM address
       without changing the prepared D-cache tag. */
    lw      $t8,0($s1)
    mfc0    $t6,$9
7:  subu    $t6,$t6,$a2
    sltiu   $t6,$t6,SRU_EDGE_AGE
    bnez    $t6,7b
     mfc0   $t6,$9
    move    $s1,$a2
    li      $t0,SRU_POISON
    li      $t1,SRU_WORD
    move    $t2,$t0
    mtc1    $t0,$f4
    mtc1    $t0,$f6
    mtc1    $t1,$f12
    li      $t3,SRU_LEFT
    li      $t4,SRU_RIGHT
    li      $t5,SRU_PRODUCT
    mtc1    $t3,$f8
    mtc1    $t4,$f10
    mtc1    $t5,$f14
    ctc1    $zero,$31
    /* The same 54-clock phase gate used by the guarded PI return
       selects the opening relative to DPC_STATUS. The timed body
       and both Count triplets keep SRU1's original PCs and spacing. */
    li      $t9,SRU_CODE
    addiu   $t9,$t9,.Lrunway-srg_image+20
    accu_count_phase_jump $s0
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lopen
     nop

    .org srg_image + SRU_OPEN_OFF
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
srg_body:
    .rept SRU_SLOTS
    nop
    .endr
    .if (. - srg_body) != SRU_SLOTS*4
    .error "single-refill body slot count changed"
    .endif
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    /* These endpoint stamps must precede any packet or RI access. */
    mfc0    $a3,$9
    sync
    mfc0    $a2,$9
    sw      $t3,SRU_STAMP+0($a1)
    sw      $t4,SRU_STAMP+4($a1)
    sw      $t5,SRU_STAMP+8($a1)
    sw      $t6,SRU_STAMP+12($a1)
    sw      $t7,SRU_STAMP+16($a1)
    sw      $a3,SRU_STAMP+20($a1)
    sw      $a2,SRU_ORDERED($a1)
    sw      $v0,SRU_EDGE($a1)
    sw      $s1,SRU_EDGE+4($a1)
    sw      $t8,SRU_PRIME($a1)
    sw      $v1,SRU_ANCHORED($a1)
    lui     $t3,0xa470
    lw      $t4,16($t3)
    sw      $t0,SRU_GPR+0($a1)
    sw      $t1,SRU_GPR+4($a1)
    sw      $t2,SRU_GPR+8($a1)
    sw      $t4,SRU_RI+4($a1)
    swc1    $f4,SRU_FPR+0($a1)
    swc1    $f6,SRU_FPR+4($a1)
    swc1    $f8,SRU_FPR+8($a1)
    swc1    $f10,SRU_FPR+12($a1)
    swc1    $f12,SRU_FPR+16($a1)
    cfc1    $t3,$31
    nop
    nop
    sw      $t3,SRU_FCSR($a1)
    tags    SRU_IPOST,SRU_DPOST
    lw      $t8,SRU_SAVED_TAG($a1)
    lw      $t9,SRU_SAVED_TAG+4($a1)
    mtc0    $t8,$28
    mtc0    $t9,$29
    nop
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    addiu   $sp,$sp,16
    jr      $ra
     nop
    .org srg_image + SRU_CODE_BYTES
srg_end:

    .set pop
