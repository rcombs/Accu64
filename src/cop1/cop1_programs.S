/* C supplies one aligned RAM window and its cache-index alias 8 KiB later. */
    .set noreorder
#include "contention/quiet_window.inc"
    .section .text.accu_cop1_cache,"ax",@progbits

/* Cache preparation touches precisely the 128 indices tested by the loop.
 * The later uncached reads condition RI history without allocating D lines.
 * Keep stack accesses outside the prepared interval.
 */
    .balign 32
    .global accu_cop1_prepare_access
accu_cop1_prepare_access:
    move    $t4,$a0
    li      $t5,128
1:  cache   0x01,0($t4)         /* Index writeback-invalidate D. */
    addiu   $t5,$t5,-1
    bnez    $t5,1b
     addiu  $t4,$t4,16
    beqz    $a1,4f              /* Invalid indices need no fill. */
     move   $t4,$a0
    li      $t5,128
    li      $t6,1
    beq     $a1,$t6,2f          /* Hit: fill the target itself. */
     li     $t6,3
    addiu   $t4,$t4,0x2000      /* Conflict: fill the other tag. */
2:  lw      $t0,0($t4)
    bne     $a1,$t6,3f
     xori   $t0,$t0,0xffff
    sw      $t0,0($t4)          /* Dirty conflict: mutate donor only. */
3:  addiu   $t5,$t5,-1
    bnez    $t5,2b
     addiu  $t4,$t4,16
4:  sync
    jr      $ra
     nop

/* Same Count, boundaries and issue pattern for each opcode. The tested
 * data and the clock result are used only after the ending timestamp.
 * Every timed iteration touches a new aligned 16-byte cache line.
 */
    .macro access name, instruction, operand, is_fp=0, wide=0
    .balign 32
    .global \name
    .ent \name
\name:
    srl     $v1,$a1,8          /* Quiet alignment flags, separate from state. */
    andi    $a1,$a1,255
    move    $t9,$ra
    /* Warm the timestamp prefix and Count window before data preparation.
     * Their residency must not depend on which caller ran or where it linked. */
    lui     $t3,%hi(5f)
    addiu   $t3,$t3,%lo(5f)
    cache   0x14,-64($t3)
    cache   0x14,-32($t3)
    cache   0x14,0($t3)          /* Fill I. */
    cache   0x14,32($t3)
    cache   0x14,64($t3)
    jal     accu_cop1_prepare_access
     move   $t7,$a0
    move    $t0,$a3
    dmtc1   $a3,$f8
    li      $t5,128
    quiet_line_align $v1,$t3,$t1,$t4,$t2,1
    /* Serialize two private uncached reads to condition recent RI history. */
    lui     $t3,0x2000
    or      $t3,$a0,$t3
    lw      $t8,0($t3)
    lw      $t8,4096($t3)
    nop
    nop
    nop
    /* The branch makes the second start spacing five CPU cycles. */
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t8,$9
    nop
    nop
    b       5f
     nop
    .balign 32
5:  mfc0    $t1,$9
    nop
    nop
    nop
6:  \instruction \operand,0($t7)
    addiu   $t5,$t5,-1
    bnez    $t5,6b
     addiu  $t7,$t7,16
    sync
    mfc0    $t2,$9
    nop
    nop
    mfc0    $v1,$9
    nop
    nop
    mfc0    $t3,$9
    nop
    nop
    subu    $v0,$t2,$t1
    sw      $t4,16($a2)
    sw      $t8,20($a2)
    sw      $t1,24($a2)
    sw      $t2,28($a2)
    sw      $v1,32($a2)
    sw      $t3,36($a2)
    .if \is_fp
    .if \wide
    dmfc1   $t0,$f8
    .else
    mfc1    $t0,$f8
    .endif
    .endif
    nop
    b       .Lcheck_donor
     sd     $t0,0($a2)
    .end \name
    .endm

    access accu_cop1_lw,lw,$t0
    access accu_cop1_lwc1,lwc1,$f8,1
    access accu_cop1_ld,ld,$t0
    access accu_cop1_ldc1,ldc1,$f8,1,1
    access accu_cop1_sw,sw,$t0
    access accu_cop1_swc1,swc1,$f8,1
    access accu_cop1_sd,sd,$t0
    access accu_cop1_sdc1,sdc1,$f8,1,1

/* Inspect the modified donor words through KSEG1 before any C stack access
 * can displace a line. Return the first differing words, or the last match.
 * a2 points to the uncached struct cache_result. v0 retains elapsed Count.
 */
.Lcheck_donor:
    lui     $t4,0x2000
    or      $t4,$a0,$t4
    addiu   $t4,$t4,0x2000
    li      $t5,0
    li      $t6,0x37812605
    li      $t7,3
    bne     $a1,$t7,7f
     nop
    xori    $t6,$t6,0xffff
7:  li      $t7,128
8:  lw      $t0,0($t4)
    xor     $t1,$t6,$t5
    bne     $t0,$t1,9f
     addiu  $t5,$t5,1
    bne     $t5,$t7,8b
     addiu  $t4,$t4,16
9:  sw      $t0,8($a2)
    jr      $t9
     sw     $t1,12($a2)

    .section .text.accu_cop1_issue,"ax",@progbits

/* The NOP control places 16 instructions at the exact same offsets.
 * A dependent chain updates f8 every time. The other arm keeps its two
 * inputs intact, with eight rotating destinations to avoid false dependencies.
 * Square root only takes one source, so it has its own operand form.
 */
    .macro operation opcode, mode, dst, rhs
    .ifc \opcode,nop
        nop
    .else
      .ifc \opcode,sqrt.s
        .if \mode
          sqrt.s \dst,$f2
        .else
          sqrt.s $f8,$f8
        .endif
      .else
        .if \mode
          \opcode \dst,$f2,\rhs
        .else
          \opcode $f8,$f8,\rhs
        .endif
      .endif
    .endif
    .endm

    .macro probe name, opcode, mode=0
    .balign 32
    .global \name
    .ent \name
\name:
    /* Warm the timed path before returning to any C code that could map
     * to the same I-cache indices. Reload the original operands on both passes. */
    addiu   $sp,$sp,-32
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    move    $a3,$a2
    li      $t8,1
    li      $a2,2
0:  lw      $t0,0($a0)          /* initial value shared by all destinations */
    lw      $t1,4($a0)          /* first repeating RHS */
    lw      $t2,8($a0)          /* second repeating RHS */
    ctc1    $zero,$31           /* round-nearest, trap enables clear */
    mtc1    $t0,$f2
    mtc1    $t1,$f4
    mtc1    $t2,$f6
    mtc1    $t0,$f8
    mtc1    $t0,$f9
    mtc1    $t0,$f10
    mtc1    $t0,$f11
    mtc1    $t0,$f12
    mtc1    $t0,$f13
    mtc1    $t0,$f14
    mtc1    $t0,$f15
    b       1f
     nop
    .balign 32
1:  mfc0    $s0,$9
    nop
    nop
    mfc0    $s1,$9
    nop
    nop
    nop
    nop
    mfc0    $v1,$9
    nop
    nop
    nop
2:  .rept 2
      operation \opcode,\mode,$f8,$f4
      operation \opcode,\mode,$f9,$f6
      operation \opcode,\mode,$f10,$f4
      operation \opcode,\mode,$f11,$f6
      operation \opcode,\mode,$f12,$f4
      operation \opcode,\mode,$f13,$f6
      operation \opcode,\mode,$f14,$f4
      operation \opcode,\mode,$f15,$f6
    .endr
    addiu   $a2,$a2,-1
    bnez    $a2,2b
     nop
    /* Consume all results before stopping the clock, even in the control. */
    mfc1    $t0,$f8
    mfc1    $t1,$f9
    mfc1    $t2,$f10
    mfc1    $t3,$f11
    mfc1    $t4,$f12
    mfc1    $t5,$f13
    mfc1    $t6,$f14
    mfc1    $t7,$f15
    mfc0    $v0,$9
    nop
    nop
    mfc0    $s2,$9
    nop
    nop
    mfc0    $a2,$9
    beqz    $t8,3f
     move   $t8,$zero
    b       0b
     move   $a2,$a3
3:
    cfc1    $t8,$31
    sw      $t0,4($a1)
    sw      $t1,8($a1)
    sw      $t2,12($a1)
    sw      $t3,16($a1)
    sw      $t4,20($a1)
    sw      $t5,24($a1)
    sw      $t6,28($a1)
    sw      $t7,32($a1)
    sw      $s0,36($a1)
    sw      $s1,40($a1)
    sw      $v1,44($a1)
    sw      $v0,48($a1)
    sw      $s2,52($a1)
    sw      $a2,56($a1)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    addiu   $sp,$sp,32
    jr      $ra
     sw     $t8,0($a1)
    .end \name
    .endm

    probe accu_cop1_nop,nop
    probe accu_cop1_add_chain,add.s
    probe accu_cop1_add_rotate,add.s,1
    probe accu_cop1_mul_chain,mul.s
    probe accu_cop1_mul_rotate,mul.s,1
    probe accu_cop1_div_chain,div.s
    probe accu_cop1_div_rotate,div.s,1
    probe accu_cop1_sqrt_chain,sqrt.s
    probe accu_cop1_sqrt_rotate,sqrt.s,1
