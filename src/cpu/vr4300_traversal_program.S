#include "vr4300_reuse.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set noreorder
    .section .text.accu_cpu_parse,"ax",@progbits
    /* Keep the launch outside the invalidated parser lines. No data
       access between the BANK edge and entry to either workload. */
    .macro walk_gate name
    .balign 32
    .globl \name
\name:
    la      $t0,\name
    la      $t1,8f
7:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,7b
     nop
    sru_refresh_poll
    move    $t8,$v0
    move    $t9,$t7
    addu    $t6,$t7,$a3
7:  mfc0    $t0,$9
    subu    $t0,$t0,$t6
    bltz    $t0,7b
     nop
    .balign 32
8:
    .endm

    .macro parse_group
    .set offset,0
    .rept 8
      record $a0,offset
      record $a1,offset
      .set offset,offset+32
    .endr
    .endm

    .macro weighted_step
    lw      $t0,4($a0)
    lw      $t1,8($a0)
    andi    $t0,$t0,7
    lw      $t2,12($a0)
    sllv    $t1,$t1,$t0
    xor     $t1,$t1,$t2
    sll     $t5,$v0,3
    srl     $v0,$v0,29
    or      $v0,$v0,$t5
    addu    $v0,$v0,$t1
    .endm

    .macro record bank, offset
    lw      $t0,\offset+4(\bank)
    lw      $t1,\offset+8(\bank)
    andi    $t0,$t0,7
    lw      $t2,\offset+12(\bank)
    sllv    $t1,$t1,$t0
    xor     $t1,$t1,$t2
    addu    $v0,$v0,$t1
    .endm

    /* Two banks with the same stride. Code and instructions are identical
       for both cache layouts and both I-cache preparations. */
    .balign 32
    walk_gate accu_cpu_parse_gate
    .globl accu_cpu_walk_parse
    .ent accu_cpu_walk_parse
accu_cpu_walk_parse:
    li      $t3,CPU_WALK_NODES/16
    move    $v0,$zero
    mfc0    $t4,$9
    nop
    nop
    nop
1:
    parse_group
    addiu   $t3,$t3,-1
    addiu   $a0,$a0,256
    bnez    $t3,1b
     addiu  $a1,$a1,256
    mfc0    $t5,$9
    nop
    nop
    nop
    subu    $t5,$t5,$t4
    sw      $t4,12($a2)
    sw      $t8,16($a2)
    sw      $t9,20($a2)
    sw      $t5,0($a2)
    sw      $v0,4($a2)
    jr      $ra
     sw     $a0,8($a2)
    .end accu_cpu_walk_parse
    .balign 32
    .globl accu_cpu_walk_parse_end
accu_cpu_walk_parse_end:

    .section .text.accu_cpu_weighted_walk,"ax",@progbits
    .balign 32
    walk_gate accu_cpu_weighted_gate
    .globl accu_cpu_weighted_walk
    .ent accu_cpu_weighted_walk
accu_cpu_weighted_walk:
    li      $t3,CPU_WALK_STEPS
    move    $v0,$zero
    mfc0    $t4,$9
    nop
    nop
    nop
1:
    weighted_step
    addiu   $t3,$t3,-1
    bnez    $t3,1b
     lw     $a0,0($a0)
    mfc0    $t5,$9
    nop
    nop
    nop
    subu    $t5,$t5,$t4
    sw      $t4,12($a1)
    sw      $t8,16($a1)
    sw      $t9,20($a1)
    sw      $t5,0($a1)
    sw      $v0,4($a1)
    jr      $ra
     sw     $a0,8($a1)
    .end accu_cpu_weighted_walk

    .section .text.accu_cpu_walk_prefix,"ax",@progbits
    /* The full training pass and the prefix execute at the same PCs.
       After training the leaf retains all live state in registers. */
    .macro walk_prefix name, parse
    .balign 32
    .globl \name
    .ent \name
\name:
    sd      $s0,56($a2)
    sd      $s1,64($a2)
    sd      $s2,72($a2)
    sd      $s3,80($a2)
    sd      $s4,88($a2)
    sd      $s5,96($a2)
    sd      $s6,104($a2)
    sd      $s7,112($a2)
    sd      $fp,120($a2)
    move    $s0,$a0
    move    $s1,$a1
    lw      $s2,4($a2)
    lw      $s3,0($a2)
    move    $s4,$a3
    la      $t0,\name
    la      $t1,.Lwalk_end\@
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    .if \parse
    li      $t3,CPU_WALK_NODES/16
    .else
    li      $t3,CPU_WALK_STEPS
    .endif
    move    $k0,$zero
    b       .Lwalk_open\@
     move   $v0,$zero

.Lwalk_arm\@:
    move    $fp,$v0
    move    $a0,$s0
    move    $a1,$s1
    sru_refresh_poll
    beqz    $v1,.Lwalk_return\@
     move   $k0,$zero
    move    $s0,$v0
    move    $s1,$t7
    /* Establish the first access's row before selecting the issue phase. */
    lui     $t0,0x2000
    or      $t0,$a0,$t0
    lw      $zero,0($t0)
    addiu   $t2,$s1,192
2:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,2b
     nop
    ori     $k0,$zero,1
    move    $v0,$zero
    move    $a3,$s4
    la      $t9,.Lwalk_pad\@+20
    accu_count_phase_jump $s3
    .balign 32
    .space 16,0
.Lwalk_pad\@:
    .space 20,0
    b       .Lwalk_open\@
     move   $t3,$s2
.Lwalk_open\@:
    mfc0    $s5,$9
    nop
    nop
    mfc0    $s6,$9
    nop
    nop
    nop
    nop
    mfc0    $s7,$9
    nop
    nop
    nop
3:
    .if \parse
    parse_group
    addiu   $t3,$t3,-1
    addiu   $a0,$a0,256
    bnez    $t3,3b
     addiu  $a1,$a1,256
    .else
    weighted_step
    addiu   $t3,$t3,-1
    bnez    $t3,3b
     lw     $a0,0($a0)
    .endif
    mfc0    $k1,$9
    nop
    nop
    mfc0    $a3,$9
    nop
    nop
    mfc0    $t8,$9
    beqz    $k0,.Lwalk_arm\@
     nop
    lui     $t0,0xa470
    lw      $t0,16($t0)
    sw      $s5,8($a2)
    sw      $s6,12($a2)
    sw      $s7,16($a2)
    sw      $k1,20($a2)
    sw      $a3,24($a2)
    sw      $t8,28($a2)
    sw      $s0,32($a2)
    sw      $s1,36($a2)
    sw      $fp,40($a2)
    sw      $v0,44($a2)
    sw      $a0,48($a2)
    sw      $t0,52($a2)
.Lwalk_return\@:
    ld      $s0,56($a2)
    ld      $s1,64($a2)
    ld      $s2,72($a2)
    ld      $s3,80($a2)
    ld      $s4,88($a2)
    ld      $s5,96($a2)
    ld      $s6,104($a2)
    ld      $s7,112($a2)
    ld      $fp,120($a2)
    jr      $ra
     nop
    .balign 32
.Lwalk_end\@:
    .end \name
    .endm

    walk_prefix accu_cpu_parser_prefix,1
    walk_prefix accu_cpu_weighted_prefix,0
