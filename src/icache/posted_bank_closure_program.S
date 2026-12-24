#include "posted_bank_closure_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .section .rodata.posted_bank_closure,"a",@progbits
    .balign 32
    .set noreorder
    .set noat
    .globl pbc_image, pbc_open, pbc_slots, pbc_ops, pbc_redirect, pbc_target

pbc_image:
    /* a0 = fixed trace, a1 = DPC Count origin, a2 = setup, a3 = phase. */
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    li      $t0,PBC_CODE
    addiu   $t1,$t0,PBC_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    li      $s0,PBC_SINK
    li      $s1,PBC_OTHER
    li      $s2,PBC_STORED
    li      $s3,PBC_TARGET
    lui     $s4,%hi(PBC_CODE+.Lfinish-pbc_image)
    addiu   $s4,$s4,%lo(PBC_CODE+.Lfinish-pbc_image)
    andi    $t0,$a2,PBC_COLD
    bnez    $t0,.Lcold
     nop
    b       .Ltags
     cache  0x14,0($s3)
.Lcold:
    cache   0x10,0($s3)
.Ltags:
    sync
    cache   0x04,0($s3)
    andi    $t1,$a2,1
    move    $s7,$s0
    mfc0    $t0,$28
    beqz    $t1,.Lprior
     sw     $t0,PBC_TAGS($a0)
    move    $s7,$s1
.Lprior:
    /* The C seeds ended with writes to B. Force them out of the active
       row before choosing either initial clean row. */
    lw      $t0,0($s0)
    xor     $t0,$t0,$zero
    lw      $s6,0($s7)
    xor     $s6,$s6,$zero
    andi    $t0,$a2,PBC_PRE_DIRTY
    beqz    $t0,.Linitial_status
     nop
    sw      $s6,0($s7)
    lw      $s6,0($s7)
    xor     $s6,$s6,$zero
.Linitial_status:
    lui     $t9,0xa470
    lw      $t0,28($t9)
    sw      $t0,PBC_PRE_STATUS($a0)

    /* Every visit has the same pair of rising edges. The refresh-only
       arms leave their last deliberate sink access before both edges. */
    sru_refresh_poll
    beqz    $v1,.Lreturn
     nop
    sw      $v0,PBC_EDGES($a0)
    sw      $t7,PBC_EDGES+4($a0)
    sru_refresh_poll
    beqz    $v1,.Lreturn
     nop
    sw      $v0,PBC_EDGES+8($a0)
    sw      $t7,PBC_EDGES+12($a0)
    lw      $t0,16($t9)
    addiu   $s5,$t7,PBC_AGE
    sw      $s6,PBC_PRIMES($a0)
    sw      $t0,PBC_RI($a0)

    /* Give the refill an open instruction row on a separate physical
       device. No instruction fill or C data access follows this prime. */
    li      $t0,PBC_TARGET_PRIME
    lw      $s6,0($t0)
    andi    $t0,$a2,PBC_CONTROL
    beqz    $t0,.Lidle
     move   $v0,$zero
    andi    $t0,$a2,PBC_WRITE_OTHER
    li      $t1,PBC_DIRTY
    beqz    $t0,.Lprime
     nop
    sw      $t1,0($s7)
.Lprime:
    lw      $v0,0($s7)
    xor     $v0,$v0,$zero
.Lidle:
    move    $a2,$v0
    lw      $s7,28($t9)
1:  mfc0    $t0,$9
    subu    $t0,$t0,$s5
    bltz    $t0,1b
     nop
    ori     $v0,$zero,PBC_RESULT
    lui     $t9,%hi(PBC_CODE+.Lrunway-pbc_image+20)
    addiu   $t9,$t9,%lo(PBC_CODE+.Lrunway-pbc_image+20)
    accu_count_phase_jump $a1
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lopen
     nop

.Lopen:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    .rept 4
    nop
    .endr
pbc_open:
    mfc0    $t2,$9
pbc_slots:
    nop
    nop
    nop
    nop
    nop
pbc_redirect:
    jr      $s3
     mfc0   $t4,$9

.Lfinish:
    /* No samples or MMIO occur until all closing stamps are in registers. */
    lui     $s0,0xa470
    lw      $s1,16($s0)
    lw      $s2,28($s0)
    sw      $t0,PBC_STAMPS($a0)
    sw      $t1,PBC_STAMPS+4($a0)
    sw      $t2,PBC_STAMPS+8($a0)
    sw      $t5,PBC_STAMPS+12($a0)
    sw      $t6,PBC_STAMPS+16($a0)
    sw      $t7,PBC_STAMPS+20($a0)
    sw      $t4,PBC_SLOT($a0)
    sw      $t8,PBC_SLOT+4($a0)
    sw      $s6,PBC_PRIMES+4($a0)
    sw      $a2,PBC_PRIMES+8($a0)
    sw      $v0,PBC_WITNESS($a0)
    sw      $s5,PBC_GATE($a0)
    sw      $s7,PBC_BANK_STATUS($a0)
    sw      $s2,PBC_BANK_STATUS+4($a0)
    cache   0x04,0($s3)
    nop
    nop
    mfc0    $t0,$28
    sw      $s1,PBC_RI+4($a0)
    sw      $t0,PBC_TAGS+4($a0)
    sw      $v1,PBC_DONE($a0)
.Lreturn:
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

    .org pbc_image+PBC_CODE_BYTES
pbc_target:
    mfc0    $t5,$9
    ori     $v1,$zero,PBC_MARKER
    mfc0    $t8,$9
    mfc0    $t6,$9
    nop
    jr      $s4
     mfc0   $t7,$9
    nop
    .balign 32

pbc_ops:
    nop
    nop
    sw      $s2,0($s0)
    nop
    sw      $s2,0($s0)
    sw      $s2,8($s0)
    lw      $v0,32($s0)
    xor     $v0,$v0,$zero
    lw      $v0,32($s1)
    xor     $v0,$v0,$zero
