    .set noreorder
    .set noat
#include "contention/quiet_window.inc"
    .section .text.accu_refill_probe,"ax",@progbits
    .balign 32
    .globl accu_refill_probe_begin, accu_refill_probe_end, accu_refill_dependent_word
    .globl accu_refill_count_begin, accu_refill_count_end, accu_refill_loop, accu_refill_load, accu_refill_follower
accu_refill_probe_begin:
    /* Args are line count with hot flag at bit 8, seven-bit index rotation,
     * independent operand, and address/readback record. Set the D-cache state here so
     * caller stack or table loads cannot evict the freshly prepared lines.
     */
    srl     $t9,$a1,8          /* Warmup calls pass zero; scored calls pass 3. */
    andi    $a1,$a1,255
    /* The code is copied to RAM. C supplies its relocated Count address. */
    lw      $t0,56($a3)
    cache   0x14,-64($t0)
    cache   0x14,-32($t0)
    cache   0x14,0($t0)
    cache   0x14,32($t0)
    cache   0x14,64($t0)
    cache   0x14,96($t0)
    lw      $t6,0($a3)
    lw      $t8,4($a3)
    move    $t0,$t6
    li      $t5,128
1:  cache   0x01,0($t0)
    addiu   $t5,$t5,-1
    bnez    $t5,1b
     addiu  $t0,$t0,16
    sync
    andi    $t1,$a0,0x100
    andi    $a0,$a0,0xff
    beqz    $t1,3f
     move   $t0,$t6
    move    $t5,$a0
2:  lw      $t1,0($t0)
    addiu   $t5,$t5,-1
    bnez    $t5,2b
     addiu  $t0,$t0,16
3:
    li      $t7,7
    subu    $t7,$t7,$a1
    move    $t3,$zero
    move    $t4,$zero
    lui     $t2,0x811c
    ori     $t2,$t2,0x9dc5
    quiet_line_align $t9,$t0,$t1,$t5,$v1,0
    /* Condition recent memory history with two uncached reads. The fixed
     * phase-aware timestamp prefix is part of this calibration contract. */
    lui     $t5,0x2000
    or      $t5,$t6,$t5
    lw      $t5,0($t5)
    lw      $t8,0($t8)
    nop
    nop
    nop
    mfc0    $t9,$9
    nop
    nop
    mfc0    $at,$9
    nop
    nop
    b       accu_refill_count_begin
     nop
    .balign 32
accu_refill_count_begin:
    mfc0    $v0,$9
    nop
    nop
    nop
accu_refill_loop:
    /* Rotate by zero for 0,1,… or by one for 0,64,1,65,….
     * Both orders visit the same 128 cache indices and address words.
     */
    srlv    $t0,$t3,$a1
    sllv    $t1,$t3,$t7
    or      $t0,$t0,$t1
    andi    $t0,$t0,127
    sll     $t0,$t0,4
    addu    $t0,$t0,$t6
accu_refill_load:
    lw      $t1,0($t0)
accu_refill_follower:
    addu    $t4,$t4,$a2
    /* Delay the common order-dependent checksum past the first-use slot. */
    sll     $t5,$t2,5
    addu    $t2,$t5,$t2
    xor     $t2,$t2,$t1
    addiu   $a0,$a0,-1
    bnez    $a0,accu_refill_loop
     addiu  $t3,$t3,1
    sync
accu_refill_count_end:
    mfc0    $v1,$9
    nop
    nop
    mfc0    $t5,$9
    nop
    nop
    mfc0    $a0,$9
    nop
    nop
    sw      $t9,32($a3)
    sw      $at,36($a3)
    sw      $v0,40($a3)
    sw      $v1,44($a3)
    sw      $t5,48($a3)
    sw      $a0,52($a3)
    sw      $v0,8($a3)
    sw      $v1,12($a3)
    sw      $t2,16($a3)
    sw      $t4,20($a3)
    sw      $t1,24($a3)
    jr      $ra
     sw     $t8,28($a3)
accu_refill_probe_end:
accu_refill_dependent_word:
    addu    $t4,$t4,$t1
