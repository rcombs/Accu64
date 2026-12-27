#include "ri_collision_layout.h"
#include "refresh_word_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.ri_collision,"a",@progbits
    .balign 32
    .globl rcs_sampler, rcs_shot, rcs_refill, rcs_no_shot, rcs_no_refill
    .macro gate reg, temp
1:  mfc0    \temp,$9
    subu    \temp,\temp,\reg
    bltz    \temp,1b
     nop
    .endm
    .macro record offset
    sw      $t0,\offset($s0)
    sw      $t1,\offset+4($s0)
    sw      $t2,\offset+8($s0)
    .endm

    /* Retain the previous read opening and the changed read closing. */
    .macro rcs_edge name,failure,alternate=0
\name:
    mfc0    $v1,$9
    addiu   $v1,$v1,24000
1:
    .if \alternate
    .globl rmb_poll_pad
rmb_poll_pad:
    .rept 4
    nop
    .endr
    .endif
    mfc0    $t3,$9
    lw      $t1,0($s1)
    mfc0    $t2,$9
    xor     $t7,$t1,$k1
    sll     $t7,$t7,15
    bltz    $t7,2f
     move   $t0,$k0
    move    $k0,$t3
    subu    $t7,$t2,$v1
    bltz    $t7,1b
     move   $k1,$t1
    b       \failure
     nop
2:  move    $k0,$t3
    jr      $ra
     move   $k1,$t1
    .endm

rcs_sampler:
    addiu   $sp,$sp,-96
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,72($sp)
    sw      $t1,76($sp)
    move    $s0,$a0
    li      $s1,0xa4700010
    lw      $s2,RCS_PORT($s0)
    lw      $s3,RCS_BANK($s0)
    lw      $s4,RCS_OFFSET($s0)
    lw      $s5,RCS_DELAY($s0)
    lw      $a0,RCS_ORIGIN($s0)
    lw      $a3,RCS_PHASE($s0)
    /* This copied dispatch opens four clocks later than the macro's
       reference body. Subtract that residue modulo six. */
    addiu   $a3,$a3,2
    sltiu   $t0,$a3,6
    addiu   $t0,$t0,-1
    andi    $t0,$t0,6
    subu    $a3,$a3,$t0
    addiu   $t9,$a1,RCS_BYTES
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t9,1b
     nop
    li      $a1,RCS_DATA
    li      $t0,RCS_HOT
    lw      $t1,0($t0)
    /* Cache hit-invalidate of a clean line, and index load tag.
       See VR4300 User's Manual §11.3.2. Only the witness can fill
       this index between these two recorded tag checks. */
    lw      $t1,0($a1)
    cache   0x11,0($a1)
    cache   0x05,0($a1)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,RCS_TAG_BEFORE($s0)
    sync
    mfc0    $k0,$9
    lw      $k1,0($s1)
.Lalign:
    bal     .Ledge
     nop
    lui     $t7,1
    and     $t7,$t1,$t7
    bne     $t7,$s3,.Lalign
     nop
    record  RCS_PRE
    bal     .Ledge
     nop
    record  RCS_PRE+12
    bal     .Ledge
     nop
    record  RCS_PRE+24
    bal     .Ledge
     nop
    record  RCS_PRE+36

    /* Count increments at half CPU rate (VR4300 §6.3.3). Use the
       immediately preceding edge's aperture midpoint as in #1588. */
    subu    $t2,$t2,$t0
    srl     $t2,$t2,1
    addu    $t2,$t2,$t0
    addiu   $t2,$t2,RCS_PERIOD
    addu    $s4,$s4,$t2
    addu    $s5,$s5,$t2
    addiu   $s6,$t2,RCS_CONFIRM_AGE
    addiu   $s7,$s6,RCS_PERIOD
    sw      $s4,RCS_SHOT_GATE($s0)
    sw      $s5,RCS_REFILL_GATE($s0)
    sync
    addiu   $t8,$s4,-RCS_GATE_LEAD
    gate    $t8,$t0
    /* Recover the same CPU-clock residue for the shot at each gate.
       This local PC-relative path remains valid after installation. */
    bal     2f
     nop
2:  addiu   $t9,$ra,.Lrunway_end-2b
    accu_count_phase_jump $a0
.Lrunway:
    .rept 5
    nop
    .endr
.Lrunway_end:
    b       .Lshot
     nop

    .balign 32
.Lshot:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
rcs_shot:
    lw      $t2,0($s2)
    addu    $t2,$t2,$zero
    mfc0    $t3,$9

    /* The demand uses an independent address and absolute Count gate.
       A late RI response can push the actual opening past this gate. */
    gate    $s5,$k0
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
rcs_refill:
    lw      $t6,0($a1)
    addu    $t6,$t6,$zero
    mfc0    $t7,$9
    gate    $s6,$k0
    mfc0    $v0,$9
    lw      $v1,0($s1)
    mfc0    $t8,$9
    gate    $s7,$k0
    mfc0    $a2,$9
    lw      $a3,0($s1)
    mfc0    $t9,$9

    sw      $t0,RCS_SHOT_FIRST($s0)
    sw      $t1,RCS_SHOT($s0)
    sw      $t2,RCS_SHOT+4($s0)
    sw      $t3,RCS_SHOT+8($s0)
    sw      $t4,RCS_REFILL_FIRST($s0)
    sw      $t5,RCS_REFILL($s0)
    sw      $t6,RCS_REFILL+4($s0)
    sw      $t7,RCS_REFILL+8($s0)
    sw      $v0,RCS_CONFIRM($s0)
    sw      $v1,RCS_CONFIRM+4($s0)
    sw      $t8,RCS_CONFIRM+8($s0)
    sw      $a2,RCS_CONFIRM+12($s0)
    sw      $a3,RCS_CONFIRM+16($s0)
    sw      $t9,RCS_CONFIRM+20($s0)
    cache   0x05,0($a1)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,RCS_TAG_AFTER($s0)

    move    $k0,$a2
    move    $k1,$a3
    bal     .Ledge
     nop
    record  RCS_POST
    bal     .Ledge
     nop
    record  RCS_POST+12
    bal     .Ledge
     nop
    record  RCS_POST+24
    li      $t0,1
    sw      $t0,RCS_STAGE($s0)
.Lreturn:
    lw      $t0,72($sp)
    lw      $t1,76($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    jr      $ra
     addiu  $sp,$sp,96

    rcs_edge .Ledge,.Lreturn
    .org rcs_sampler+RCS_BYTES
rcs_no_shot:
    move    $t2,$zero
rcs_no_refill:
    move    $t6,$zero
#include "ri_collision_demand_program.inc"
#include "boot_fetch_program.inc"
    .set pop
