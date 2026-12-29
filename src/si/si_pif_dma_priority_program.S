#include "si_pif_dma_priority_layout.h"
#include "si_serial_phase.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.470.si_pif_dma_priority,"a",@progbits
    .balign 32
    .globl pda_image, pda_end, pda_first, pda_second, pda_observe
    .globl pda_first_read, pda_first_write, pda_second_read, pda_second_write, pda_sham

    /* Both replaceable instructions have the same dependent-use slot.
       The LW result is measured through that use. A SW close can
       precede device acceptance (VR4300 UM §§4.9 and 6.3.3). */
    .macro pda_slot point,offset,action=sham
    si_count_taps $t4,$t5,$t6
    move    $t7,$zero
\point:
    .ifeqs "\action","load"
    lw      $t7,0($s2)
    .else
    or      $t7,$zero,$zero
    .endif
    or      $t7,$t7,$zero
    si_count_taps $t0,$t1,$t2
    si_save_count \offset,$t4,$t5,$t6
    si_save_count \offset+PDA_SLOT_CLOSE,$t0,$t1,$t2
    sw      $t7,\offset+PDA_SLOT_VALUE($a0)
    .endm

    /* A blocked first access can miss the deadline by many serial
       periods. Move directly to a reachable point on the same grid. */
    .macro pda_reach margin
    mfc0    $t0,$9
    addiu   $t0,$t0,\margin
    subu    $t1,$t0,$s7
    blez    $t1,.Lreachable\@
     nop
    addiu   $t1,$t1,64+PDA_SERIAL_PERIOD-1
    ori     $t2,$zero,PDA_SERIAL_PERIOD
    divu    $zero,$t1,$t2
    mfhi    $t2
    subu    $t1,$t1,$t2
    addu    $s7,$s7,$t1
.Lreachable\@:
    .endm

pda_image:
    sd      $ra,PDA_SAVE($a0)
    sd      $s0,PDA_SAVE+8($a0)
    sd      $s1,PDA_SAVE+16($a0)
    sd      $s2,PDA_SAVE+24($a0)
    sd      $s3,PDA_SAVE+32($a0)
    sd      $s4,PDA_SAVE+40($a0)
    sd      $s5,PDA_SAVE+48($a0)
    sd      $s6,PDA_SAVE+56($a0)
    sd      $s7,PDA_SAVE+64($a0)
    sd      $fp,PDA_SAVE+72($a0)
    li      $t0,PDA_CODE
    addiu   $t1,$t0,pda_end-pda_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    move    $t0,$a0
    addiu   $t1,$a0,PDA_BYTES
2:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,2b
     nop
    lw      $s0,PDA_ADDRESS_0($a0)
    lw      $s1,PDA_VALUE_0($a0)
    lw      $s2,PDA_ADDRESS_1($a0)
    lw      $s3,PDA_VALUE_1($a0)
    lw      $s6,PDA_AGE($a0)
    lw      $s7,PDA_PHASE($a0)
    lw      $fp,PDA_INTERLOCK($a0)
    li      $t7,0xbfc007d8
    sync

    /* The dependent PIF guard supplies the serial reference. The
       caller stages both packets and samples RI/VI before it. */
    lw      $t7,0($t7)
    or      $t7,$t7,$zero
    si_count_taps $s4,$t1,$t2
    si_save_count PDA_REF,$s4,$t1,$t2
    sw      $t7,PDA_GUARD($a0)
    subu    $s5,$t1,$s4
    addiu   $s5,$s5,-1
    bal     .Lfirst_grid
     addiu  $s7,$s7,PDA_FIRST
    move    $v0,$s7
    bal     .Lgate
     move   $v1,$s5
    pda_slot pda_first,PDA_SLOT_0

    /* When simultaneous offers could change a clear sticky error
       latch, read SI_STATUS before the second gate. A withheld
       offer can still have an independent later observation. */
    beqz    $fp,.Lordinary
     addu   $s7,$s7,$s6
    pda_reach 64
    addiu   $v0,$s7,-40
    bal     .Lgate
     move   $v1,$s5
    lui     $t8,0xa480
    mfc0    $t0,$9
    lw      $t7,24($t8)
    mfc0    $t1,$9
    sw      $t0,PDA_PRECHECK($a0)
    sw      $t7,PDA_PRECHECK+4($a0)
    sw      $t1,PDA_PRECHECK+8($a0)
    andi    $t0,$t7,3
    bnez    $t0,.Lafter
     sw     $t0,PDA_HELD($a0)
    b       .Lsecond
     nop

.Lordinary:
    /* A blocking LW can consume the scheduled gap. Move the next
       opening by complete serial periods when the CPU cannot reach it. */
    pda_reach 32
.Lsecond:
    move    $v0,$s7
    bal     .Lgate
     move   $v1,$s5
    pda_slot pda_second,PDA_SLOT_1
.Lafter:
    lw      $s2,PDA_AFTER_ADDRESS($a0)
    beqz    $s2,.Lheld
     lw     $s6,PDA_AFTER_AGE($a0)
    addu    $s7,$s7,$s6
    pda_reach 32
    move    $v0,$s7
    bal     .Lgate
     move   $v1,$s5
    pda_slot pda_observe,PDA_SLOT_2,load
    b       .Lreturn
     move   $v0,$zero
.Lheld:
    b       .Lreturn
     move   $v0,$zero
.Lgate:
    si_gate_count .Lbad
.Lbad:
    ori     $v0,$zero,1
.Lreturn:
    ld      $ra,PDA_SAVE($a0)
    ld      $s0,PDA_SAVE+8($a0)
    ld      $s1,PDA_SAVE+16($a0)
    ld      $s2,PDA_SAVE+24($a0)
    ld      $s3,PDA_SAVE+32($a0)
    ld      $s4,PDA_SAVE+40($a0)
    ld      $s5,PDA_SAVE+48($a0)
    ld      $s6,PDA_SAVE+56($a0)
    ld      $s7,PDA_SAVE+64($a0)
    ld      $fp,PDA_SAVE+72($a0)
    jr      $ra
     nop

    /* Keep all visits on the first guard's serial grid. A later
       dependent return can move within one 48-Count period without
       moving that grid. Keep its raw taps and align the offer. */
.Lfirst_grid:
    lw      $t0,PDA_GRID_VALID($a0)
    beqz    $t0,.Lfirst_ready
     addu   $s7,$s7,$s4
    lw      $t0,PDA_GRID_COUNT($a0)
    lw      $s5,PDA_GRID_HALF($a0)
    subu    $t0,$s4,$t0
    ori     $t1,$zero,PDA_SERIAL_PERIOD
    divu    $zero,$t0,$t1
    mfhi    $t0
    sltiu   $t1,$t0,PDA_SERIAL_PERIOD/2
    bnez    $t1,.Lfirst_ready
     subu   $s7,$s7,$t0
    addiu   $s7,$s7,PDA_SERIAL_PERIOD
.Lfirst_ready:
    jr      $ra
     nop
    .balign 32
pda_end:

pda_first_read:
    lw      $t7,0($s0)
pda_first_write:
    sw      $s1,0($s0)
pda_second_read:
    lw      $t7,0($s2)
pda_second_write:
    sw      $s3,0($s2)
pda_sham:
    or      $t7,$zero,$zero
    .set pop
