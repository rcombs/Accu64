#include "rdp_read_width_layout.h"
#include "cpu/count_phase_gate.inc"

    .set noreorder
    .set noat
    .set mips3
    .section .text.accu64.after_timing.rdp_read_width,"ax",@progbits
    .balign 32

    /* The caller prepares VI, the surfaces and the command list. Preload
       the complete launch path and its report lines before observing the
       beam. After warming, only the tagged uncached word, hardware ports
       and the already resident report lines participate until return. */
    .globl accu_rdp_read_width_run
    .type accu_rdp_read_width_run,@function
accu_rdp_read_width_run:
    daddiu  $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    move    $s0,$a0
    lw      $s1,RWL_RUN_TARGET($a1)
    lw      $s2,RWL_RUN_BODY($a1)
    lw      $s3,RWL_RUN_ORIGIN($a1)
    lw      $s4,RWL_RUN_DUE($a1)
    lw      $s5,RWL_RUN_START($a1)
    lw      $s6,RWL_RUN_END($a1)
    la      $t0,.Lwait_line
    la      $t1,.Lprogram_end
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    move    $t0,$s0
    addiu   $t1,$s0,RWL_REPORT_BYTES+16
2:  lw      $t3,0($t0)
    addiu   $t0,$t0,16
    sltu    $t2,$t0,$t1
    bnez    $t2,2b
     nop
    lui     $a0,0xa440                       # VI
    lui     $a1,0xa470                       # RI
    lui     $v0,0xa410                       # DPC
    lui     $v1,0xa430                       # MI
    li      $a2,1875000                      # 40 ms on the NTSC fixture
    mfc0    $s7,$9

    .balign 32
.Lwait_line:
    lw      $t0,RWL_VI_CURRENT($a0)
    andi    $t0,$t0,0x3fe
    ori     $t1,$zero,RWL_LINE-12
    beq     $t0,$t1,.Lbank_prepare
     mfc0   $t2,$9
    subu    $t2,$t2,$s7
    sltu    $t2,$t2,$a2
    bnez    $t2,.Lwait_line
     nop
    b       .Lexit
     move   $v0,$zero

.Lbank_prepare:
    mfc0    $t4,$9
    lw      $t5,16($a1)
    move    $t6,$t4
    lui     $t7,1                            # BANK
.Lbank:
    mfc0    $t0,$9
    lw      $t1,16($a1)
    mfc0    $t2,$9
    xor     $t3,$t1,$t5
    and     $t3,$t3,$t7
    beqz    $t3,.Lbank_next
     nop
    lw      $t3,RWL_BANK_EDGE($s0)
    lw      $t8,RWL_BANK_EDGE+4($s0)
    sw      $t3,RWL_PRIOR_BANK($s0)
    sw      $t8,RWL_PRIOR_BANK+4($s0)
    sw      $t4,RWL_BANK_EDGE($s0)
    sw      $t2,RWL_BANK_EDGE+4($s0)
    sw      $t1,RWL_BANK_AT_EDGE($s0)
.Lbank_next:
    move    $t4,$t0
    move    $t5,$t1
    lw      $t3,RWL_VI_CURRENT($a0)
    andi    $t3,$t3,0x3fe
    ori     $t8,$zero,RWL_LINE-2
    beq     $t3,$t8,.Lbeam_prepare
     subu   $t3,$t2,$t6
    sltiu   $t3,$t3,18000                   # More than five NTSC lines
    bnez    $t3,.Lbank
     nop

.Lbeam_prepare:
    mfc0    $t4,$9
    lw      $t5,RWL_VI_CURRENT($a0)
    ori     $t6,$zero,RWL_LINE-2
    ori     $t7,$zero,RWL_LINE
.Lbeam:
    mfc0    $t0,$9
    lw      $t1,RWL_VI_CURRENT($a0)
    mfc0    $t2,$9
    andi    $t3,$t5,0x3fe
    bne     $t3,$t6,.Lnext_beam
     andi   $t3,$t1,0x3fe
    beq     $t3,$t7,.Lbeam_found
     nop
.Lnext_beam:
    move    $t4,$t0
    subu    $t2,$t2,$s7
    sltu    $t2,$t2,$a2
    bnez    $t2,.Lbeam
     move   $t5,$t1
    b       .Lexit
     move   $v0,$zero

.Lbeam_found:
    move    $s7,$t2
    sw      $s7,RWL_EPOCH($s0)
    sw      $t5,RWL_PREVIOUS_LINE($s0)
    sw      $t1,RWL_EDGE_LINE($s0)
    sw      $t4,RWL_BEAM($s0)
    sw      $s7,RWL_BEAM+4($s0)
    lw      $t0,16($a1)
    sw      $t0,RWL_BANK_BEFORE($s0)
    addiu   $t2,$s7,RWL_PRIME_AT
3:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,3b
     nop
    mfc0    $t0,$9
    lw      $t1,0($s1)
    mfc0    $t2,$9
    sw      $t0,RWL_PRIME($s0)
    sw      $t2,RWL_PRIME+4($s0)
    sw      $t1,RWL_PRIME_WORD($s0)

    addiu   $t2,$s7,RWL_SUBMIT-RWL_GATE_LEAD
    la      $t9,.Loffer_runway+20
    move    $a3,$zero
4:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,4b
     nop
    accu_count_phase_jump $s3
.Loffer_runway:
    .rept 5
    nop
    .endr
    b       .Loffer
     nop
.Loffer:
    /* Same START/END slots and fixed CPU/RCP opening phase. The idle
       visit annuls both stores. Record END's actual Count aperture. */
    bnel    $s6,$zero,5f
     sw     $s5,0($v0)
5:  mfc0    $t1,$9
    bnel    $s6,$zero,6f
     sw     $s6,4($v0)
6:  mfc0    $t2,$9
    sw      $t1,RWL_ISSUE($s0)
    sw      $t2,RWL_ISSUE+4($s0)
    addu    $s4,$s4,$t1

    addiu   $t2,$s4,-320
7:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,7b
     nop
    lw      $t5,RWL_VI_CURRENT($a0)
    mfc0    $t0,$9
    lw      $t1,8($v0)
    lw      $t2,12($v0)
    lw      $t3,8($v1)
    mfc0    $t4,$9
    sw      $t5,RWL_SAMPLE_LINE($s0)
    sw      $t0,RWL_BEFORE($s0)
    sw      $t1,RWL_BEFORE+4($s0)
    sw      $t2,RWL_BEFORE+8($s0)
    sw      $t3,RWL_BEFORE+12($s0)
    sw      $t4,RWL_BEFORE+16($s0)

    addiu   $t2,$s4,-RWL_GATE_LEAD
    la      $t9,.Lsample_runway+20
    lw      $a3,RWL_PHASE($s0)
    move    $a0,$s1
    addiu   $a1,$s0,RWL_TIMED
8:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,8b
     nop
    accu_count_phase_jump $s3
.Lsample_runway:
    .rept 5
    nop
    .endr
    b       .Lsample
     nop
.Lsample:
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
    jalr    $s2
     nop

    mfc0    $t0,$9
    lw      $t1,8($v0)
    lw      $t2,12($v0)
    lw      $t3,8($v1)
    mfc0    $t4,$9
    lui     $a0,0xa440
    lw      $t5,RWL_VI_CURRENT($a0)
    sw      $t0,RWL_AFTER($s0)
    sw      $t1,RWL_AFTER+4($s0)
    sw      $t2,RWL_AFTER+8($s0)
    sw      $t3,RWL_AFTER+12($s0)
    sw      $t4,RWL_AFTER+16($s0)
    sw      $t5,RWL_SAMPLE_LINE+4($s0)
    ori     $v0,$zero,1
.Lexit:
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
     daddiu $sp,$sp,80
    .size accu_rdp_read_width_run,.-accu_rdp_read_width_run

    .macro sample name, operation
    .balign 32
    .globl \name
    .type \name,@function
\name:
    mfc0    $t0,$9
    .ifc \operation,or
    or      $t1,$a0,$zero
    .else
    \operation $t1,0($a0)
    .endif
    xori    $t1,$t1,0x1357
    mfc0    $t2,$9
    b       .Lrecord
     sw     $t0,0($a1)
    nop
    nop
    .size \name,.-\name
    .if (.-\name) != 32
    .error "Timed load must fit in a single I-cache line"
    .endif
    .endm

    sample accu_rdp_read_width_sham, or
    sample accu_rdp_read_width_lhu, lhu
    sample accu_rdp_read_width_lw, lw

.Lrecord:
    /* The branch and its delay slot give the first three-clock gap.
       The warmer keeps this return line resident through both taps. */
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    sw      $t2,4($a1)
    sw      $t1,8($a1)
    sw      $t3,12($a1)
    sw      $t4,16($a1)
    sw      $t6,RWL_CLOSE_TAPS-RWL_TIMED($a1)
    sw      $t7,RWL_CLOSE_TAPS-RWL_TIMED+4($a1)
    jr      $ra
     sw     $t5,20($a1)
    .balign 32
.Lprogram_end:
