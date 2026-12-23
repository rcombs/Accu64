#include "vi_staged_write_layout.h"

    .section .rodata.vi_staged_write,"a",@progbits
    .balign 32
    .set noreorder
    .globl vi_staged_write_image

/* a0 is the output, a1 the CURRENT target (zero for stopped),
 * a2 the lane mask or address-only selector, a3 the four lane words.
 * All cache fills and data reads precede the CURRENT anchor.
 * VR4300 User's Manual §6.3.3 gives the Count rate. VI_CURRENT gives
 * the progressive line edge in half-line units. */
vi_staged_write_image:
    addiu   $sp, $sp, -40
    sw      $ra, 32($sp)
    sw      $s0, 0($sp)
    sw      $s1, 4($sp)
    sw      $s2, 8($sp)
    sw      $s3, 12($sp)
    sw      $s4, 16($sp)
    sw      $s5, 20($sp)
    sw      $s6, 24($sp)
    sw      $s7, 28($sp)
    lw      $t0, 0($a3)
    lw      $t1, 4($a3)
    lw      $t2, 8($a3)
    lw      $t3, 12($a3)
    bal     1f
     nop
1:  addiu   $t4, $ra, .Lbegin-1b
    addiu   $t5, $ra, .Lend-1b
2:  cache   0x14, 0($t4)
    addiu   $t4, $t4, 32
    bne     $t4, $t5, 2b
     nop
    sync
    b       .Lbegin
     nop

    .balign 32
.Lbegin:
    lui     $t4, 0xa440
    lui     $a3, 16                  /* Count budget exceeds one field. */
    mfc0    $t5, $9
    move    $s0, $0
    move    $s1, $0
    move    $s2, $0
    move    $s3, $0
    move    $s4, $0
    move    $s5, $0
    move    $s6, $0
    move    $s7, $0
    move    $t8, $0
    move    $v1, $0
    move    $t6, $0
    beqz    $a1, .Loffer
     move   $t7, $0

    /* Retain Count from before the last old read and after the first
     * new read. Require the actual predecessor rather than accepting
     * entry partway through the desired line. */
    addiu   $t9, $a1, -2
.Lanchor:
    mfc0    $v0, $9
    lw      $t6, 16($t4)
    mfc0    $v1, $9
    andi    $t6, $t6, 1022
    bne     $t6, $t9, 3f
     nop
    move    $s0, $v0
    move    $s7, $a1                /* Saw the predecessor, including at Count rollover. */
3:  bne     $t6, $a1, 4f
     nop
    beqz    $s7, 4f
     nop
    b       .Ldelay
     move   $s1, $v1
4:  subu    $v0, $v1, $t5
    sltu    $v0, $v0, $a3
    bnez    $v0, .Lanchor
     nop
    b       .Lsave
     move   $v0, $0

.Ldelay:
    mfc0    $v0, $9
    subu    $v0, $v0, $s1
    sltiu   $v0, $v0, VSW_DELAY
    bnez    $v0, .Ldelay
     nop
.Loffer:
    lw      $s2, 16($t4)
    beqz    $a1, .Lissue
     andi   $v0, $s2, 1022
    beq     $v0, $a1, .Lissue
     nop
    b       .Lsave
     addiu  $v0, $0, VSW_MISSED_OFFER
.Lissue:
    mfc0    $s3, $9
    beqz    $a2, .Lfence
     move   $s4, $s3

    .macro lane number, word
    andi    $v0, $a2, (VSW_ADDRESS_ONLY | (1 << \number))
    beqz    $v0, 8f
     addiu  $t9, $0, VSW_SLOT+\number
    sw      $t9, 56($t4)
    andi    $v0, $a2, (1 << \number)
    beqz    $v0, 8f
     nop
    .if \number == 3
    mfc0    $s4, $9
    .endif
    sw      \word, 60($t4)
8:
    .endm

    lane    0, $t0
    lane    1, $t1
    lane    2, $t2
    lane    3, $t3
.Lfence:
    sync
    lw      $t8, 0($t4)             /* Complete the preceding CPU MMIO accesses. */
    mfc0    $s5, $9
    lw      $s6, 16($t4)
    beqz    $a1, .Lstopped
     move   $s7, $0

    /* Close the run in vertical blank before the next active line.
     * The Count deadline excludes a later field. */
    ori     $a3, $0, VSW_STOP_LIMIT
.Lblank:
    lw      $t6, 16($t4)
    mfc0    $v1, $9
    subu    $v0, $v1, $s0
    sltu    $v0, $v0, $a3
    beqz    $v0, .Lmissed_stop
     andi   $t6, $t6, 1022
    addiu   $v0, $t6, -VSW_STOP_BEAM
    sltiu   $v0, $v0, 8
    beqz    $v0, .Lblank
     nop
.Lstop:
    mfc0    $s7, $9
    sw      $0, 0($t4)
    sync
    lw      $t7, 0($t4)
    mfc0    $v1, $9
    b       .Lsave
     addiu  $v0, $0, VSW_STOPPED
.Lmissed_stop:
    b       .Lsave
     addiu  $v0, $0, VSW_MISSED_STOP
.Lstopped:
    move    $t6, $0
    move    $v1, $0
    addiu   $v0, $0, VSW_STOPPED
.Lsave:
    /* Samples, stack, and caller code can touch memory only after
     * the fenced stop or bounded exit. */
    sw      $s0, 0($a0)
    sw      $s1, 4($a0)
    sw      $s2, 8($a0)
    sw      $s3, 12($a0)
    sw      $s4, 16($a0)
    sw      $s5, 20($a0)
    sw      $s6, 24($a0)
    sw      $t8, 28($a0)
    sw      $t6, 32($a0)
    sw      $s7, 36($a0)
    sw      $t7, 40($a0)
    sw      $v1, 44($a0)
    lw      $s0, 0($sp)
    lw      $s1, 4($sp)
    lw      $s2, 8($sp)
    lw      $s3, 12($sp)
    lw      $s4, 16($sp)
    lw      $s5, 20($sp)
    lw      $s6, 24($sp)
    lw      $s7, 28($sp)
    lw      $ra, 32($sp)
    jr      $ra
     addiu  $sp, $sp, 40
    .balign 32
.Lend:
    .space VSW_IMAGE_BYTES - (. - vi_staged_write_image)
