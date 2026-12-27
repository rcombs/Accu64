#include "ri_dirty_history_layout.h"
#include "cpu/count_phase_gate.inc"
#include "sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.ri_dirty_history,"a",@progbits
    .balign 32
    .globl dsh_image, dsh_store, dsh_donor_even, dsh_donor_odd, dsh_donor_ops
dsh_image:
    /* a0 = uncached live record, a1 = DPC origin, a2 = phase,
       a3 = anchoring BANK value (0/1). Save before clearing D-cache. */
    sd      $ra,DSH_SAVED($a0)
    sd      $s0,DSH_SAVED+8($a0)
    sd      $s1,DSH_SAVED+16($a0)
    sd      $s2,DSH_SAVED+24($a0)
    sd      $s3,DSH_SAVED+32($a0)
    sd      $s4,DSH_SAVED+40($a0)
    sd      $s5,DSH_SAVED+48($a0)
    sd      $s6,DSH_SAVED+56($a0)
    sd      $s7,DSH_SAVED+64($a0)
    mfc0    $t0,$28
    sw      $t0,DSH_SAVED+72($a0)
    move    $s0,$a0
    li      $s1,DSH_TARGET
    lw      $s2,DSH_END($a0)
    move    $s3,$a1
    move    $s4,$a2
    lw      $a2,DSH_EPOCH($s0)
    lw      $k1,DSH_CONTROL($s0)
    li      $t0,DSH_TARGET
    addiu   $t1,$t0,DSH_LINES*16
1:  cache   0x01,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,1b
     nop
    li      $t0,DSH_CODE
    addiu   $t1,$t0,DSH_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync

    ori     $k0,$zero,16
.Lseek:
    beqz    $a3,.Lfall
     nop
    sru_refresh_poll 1024
    b       .Lanchor
     nop
.Lfall:
    sru_refresh_poll 1024,1
.Lanchor:
    beqz    $v1,.Lreturn
     lw     $a1,16($t9)
    move    $s5,$v0
    move    $s6,$t7
    bnez    $a2,.Lgrid
     move   $s7,$s6
    b       .Lscrub
     nop
.Lgrid:
    /* Bound the scheduling work even for the last cut in a cohort. */
    subu    $t2,$s6,$a2
    addiu   $t2,$t2,DSR_BANK_PERIOD/2
    ori     $t3,$zero,DSR_BANK_PERIOD
    divu    $zero,$t2,$t3
    mflo    $t2
    /* A multiple of three opportunities preserves the Count
       residue of the local grid. Keep BANK polarity fixed as
       well, so paired cuts have the same oscillator phase to
       within the divider drift over the cohort. */
    ori     $t4,$zero,3
    nop
    divu    $zero,$t2,$t4
    mfhi    $t4
    beqz    $t4,1f
     addiu  $k0,$k0,-1
    bnez    $k0,.Lseek
     nop
    b       .Lreturn
     nop
1:
    multu   $t2,$t3
    mflo    $t2
    addu    $s7,$a2,$t2

.Lscrub:
    /* Open two rows in every physical bank, as in RRG1. The
       first target row and both donor rows are then preopened.
       No sample, stack or report writes follow this preparation
       until after the independently terminated stream. */
    li      $t0,0xa0004000
    li      $t1,0xa0804000
    lui     $t2,0x0010
1:  lw      $zero,0($t0)
    lw      $zero,0x800($t0)
    addu    $t0,$t0,$t2
    bne     $t0,$t1,1b
     nop
    lw      $t3,DSH_LEAD($s0)
    lui     $t0,0x2000
    or      $t0,$s1,$t0
    lw      $zero,0($t0)
    li      $t0,RRG_EVEN_WORD
    li      $t1,RRG_PEER_WORD
    lw      $zero,0($t0)
    lw      $zero,0($t1)
    sync
dsh_donor_even:
    lw      $zero,0($t0)
dsh_donor_odd:
    lw      $zero,0($t1)
    sync
    bnez    $k1,.Lmask
     addu   $t3,$t3,$s7
    li      $a0,DSR_MARK
    /* Round the planned Count to the requested DPC phase. The
       six-clock poll opens exactly fourteen clocks after the
       decisive Count read, on the same half. */
    move    $v0,$t3
    subu    $t7,$v0,$s3
    fold    16,0xffff
    fold    8,0xff
    fold    4,0xf
    fold    2,3
    fold    2,3
    fold    2,3
    reduce  3
    srl     $t3,$s4,1
    addiu   $t3,$t3,3
    subu    $t7,$t3,$t7
    reduce  3
    addu    $t2,$v0,$t7
    addiu   $t2,$t2,-7
    move    $a3,$s4
    lui     $t9,DSH_CODE>>16
    ori     $t9,$t9,(DSH_CODE&0xffff)+(.Lpad-dsh_image)+20
    accu_count_phase_jump $s3
.Lpad:
    .space 20,0
    b       .Lpoll
     nop
.Lpoll:
    mfc0    $v0,$9
    nop
    subu    $v0,$v0,$t2
    nop
    bltz    $v0,.Lpoll
     nop
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
dsh_store:
    /* DSR1's four-store loop with three fixed issue slots. Every
       allocation misses in D-cache, and no dirty victim is replaced.
       VR4300 UM §§4.6.6–7 and 11.3.2 describe the refill path. */
    sw      $a0,0($s1)
    sw      $a0,4($s1)
    sw      $a0,8($s1)
    nop
    nop
    nop
    addiu   $s1,$s1,16
    bne     $s1,$s2,dsh_store
     sw     $a0,-4($s1)
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    sync
    lui     $t9,0xa470
    mfc0    $t6,$9
    lw      $t7,16($t9)
    mfc0    $t8,$9
    sw      $t0,DSH_OPEN($s0)
    sw      $t1,DSH_OPEN+4($s0)
    sw      $t2,DSH_OPEN+8($s0)
    sw      $t3,DSH_CLOSE($s0)
    sw      $t4,DSH_CLOSE+4($s0)
    sw      $t5,DSH_CLOSE+8($s0)
    sw      $t6,DSH_POST($s0)
    sw      $t8,DSH_POST+4($s0)
    sw      $t7,DSH_POST+8($s0)

    /* Check each allocated target tag and the backing RAM seed
       before the explicit writeback. */
    li      $t0,DSH_TARGET
    li      $t1,0x0fffffc0
    li      $t2,0x1ffff000
    lui     $t3,0x2000
    li      $t4,DSR_SEED
    move    $t6,$zero
1:  cache   0x05,0($t0)
    and     $t5,$t0,$t2
    srl     $t5,$t5,4
    ori     $t5,$t5,0xc0
    mfc0    $t7,$28
    and     $t7,$t7,$t1
    xor     $t7,$t7,$t5
    sltu    $t7,$zero,$t7
    addu    $t6,$t6,$t7
    or      $t7,$t0,$t3
    lw      $t7,0($t7)
    xor     $t7,$t7,$t4
    sltu    $t7,$zero,$t7
    addu    $t6,$t6,$t7
    cache   0x01,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$s2,1b
     nop
    sync
    sw      $t6,DSH_CACHE_ERRORS($s0)
    ori     $t1,$zero,1
    b       .Lrecord
     nop

.Lmask:
    /* Setup controls run without a store stream. Only these visits
       read RI_BANK_STATUS, at setup and well after each opportunity.
       Fixed late reads leave both strobe windows free of RI traffic. */
    lui     $t9,0xa470
    lw      $a0,28($t9)
    addiu   $t3,$s6,DSR_BANK_PERIOD+224
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t3
    bltz    $t0,1b
     nop
    mfc0    $t8,$9
    lw      $a2,28($t9)
    lw      $t6,16($t9)
    mfc0    $k1,$9
    addiu   $t3,$t3,DSR_BANK_PERIOD
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t3
    bltz    $t0,1b
     nop
    mfc0    $v0,$9
    lw      $a3,28($t9)
    lw      $t5,16($t9)
    mfc0    $t7,$9
    sw      $a0,DSH_MASK($s0)
    sw      $a2,DSH_MASK+4($s0)
    sw      $a3,DSH_MASK+8($s0)
    sw      $t8,DSH_OPEN($s0)
    sw      $k1,DSH_OPEN+4($s0)
    sw      $t6,DSH_OPEN+8($s0)
    sw      $v0,DSH_CLOSE($s0)
    sw      $t7,DSH_CLOSE+4($s0)
    sw      $t5,DSH_CLOSE+8($s0)
    ori     $t1,$zero,2
.Lrecord:
    sw      $s5,DSH_ANCHOR($s0)
    sw      $s6,DSH_ANCHOR+4($s0)
    sw      $a1,DSH_ANCHOR+8($s0)
    sw      $s7,DSH_GRID($s0)
    sw      $t1,DSH_DONE($s0)
.Lreturn:
    lw      $t0,DSH_SAVED+72($s0)
    mtc0    $t0,$28
    move    $t0,$s0
    ld      $ra,DSH_SAVED($t0)
    ld      $s0,DSH_SAVED+8($t0)
    ld      $s1,DSH_SAVED+16($t0)
    ld      $s2,DSH_SAVED+24($t0)
    ld      $s3,DSH_SAVED+32($t0)
    ld      $s4,DSH_SAVED+40($t0)
    ld      $s5,DSH_SAVED+48($t0)
    ld      $s6,DSH_SAVED+56($t0)
    ld      $s7,DSH_SAVED+64($t0)
    jr      $ra
     nop
    .org dsh_image+DSH_CODE_BYTES

dsh_donor_ops:
    sw      $zero,0($t0)
    sw      $zero,0($t1)
    .set pop
