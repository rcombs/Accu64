#include "ifetch_count_reset_layout.h"
#include "ifetch_sp_cached_horizontal_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.sp_cached_horizontal,"a",@progbits
    .balign 32
    .globl chr_image, chr_demand, chr_shifted_demand, chr_lw

    /* Both endpoints must contain every valid physical tag. The path
       between checks uses only these lines, with interrupts masked.
       VR4300 UM §§5.4.8 and 11.2.1: Index Load Tag leaves the line
       resident and the two intervening instructions cover TagLo. */
    .macro check_tags differences
    li      $t0,SCR_RUNNER
    addiu   $t1,$t0,CHR_IMAGE_BYTES
    li      $at,((SCR_RUNNER & 0x1ffff000) >> 4) | 0x80
    move    \differences,$zero
1:  cache   0x04,0($t0)
    addiu   $t0,$t0,32
    nop
    mfc0    $t2,$28
    nop
    nop
    xor     $t2,$t2,$at
    bne     $t0,$t1,1b
     or     \differences,\differences,$t2
    li      $at,CHR_TAG_MASK
    and     \differences,\differences,$at
    .endm

    /* a0 is the SCR live record, a1 the already chosen KSEG1 address,
       a2 the DPC origin, a3 the requested phase. No stack is live. */
chr_image:
    sd      $s0,SCR_SAVED+8($a0)
    sd      $s1,SCR_SAVED+16($a0)
    sd      $s2,SCR_SAVED+24($a0)
    sd      $s3,SCR_SAVED+32($a0)
    sd      $s4,SCR_SAVED+40($a0)
    sd      $s5,SCR_SAVED+48($a0)
    sd      $s6,SCR_SAVED+56($a0)
    move    $s0,$a0
    move    $s2,$a1
    lw      $s3,SCR_SEED($s0)
    mfc0    $s1,$28
    mfc0    $a0,$29
    li      $t0,SCR_RUNNER
    addiu   $t1,$t0,CHR_IMAGE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    check_tags $s4

    /* Keep the same independent absolute gate and short common prime
       as SPA1. The prime precedes phase selection and the opening. */
    mfc0    $t0,$9
    subu    $t0,$s3,$t0
    slti    $t0,$t0,128
    bnez    $t0,.Lrestore
     nop
    li      $t0,SCR_PRIME | 0x20000000
    lw      $s6,0($t0)
    or      $s6,$s6,$zero
    addiu   $t2,$s3,-8
    addiu   $t7,$a3,4
    reduce  6
    move    $a3,$t7
    .equ    .Lrunway_pc,SCR_RUNNER+(.Lrunway_end-chr_image)
    lui     $t9,SCR_RUNNER>>16
    ori     $t9,$t9,.Lrunway_pc & 0xffff
    accu_count_phase_jump $a2

    .balign 32
    .rept 5
    nop
    .endr
.Lrunway_end:
    b       .Lwait
     nop
.Lwait:
    mfc0    $t0,$9
    nop
    nop
    subu    $t0,$t0,$t2
    bltz    $t0,.Lwait
     nop
    b       .Lopen
     nop

    .org chr_image+CHR_OPEN_OFF
.Lopen:
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
.Lopening:
    mfc0    $t5,$9
    nop
    .org .Lopening+4*CHR_ENTRY_CLOCK
    mfc0    $v1,$9
    .rept CHR_PRE_CLOCK-CHR_ENTRY_CLOCK-1
    xor     $t0,$s2,$zero
    .endr
    mfc0    $t9,$9
    .rept CHR_LOAD_CLOCK-CHR_PRE_CLOCK-1
    xor     $t0,$s2,$zero
    .endr
chr_demand:
    or      $v0,$s2,$zero       /* Sham or one uncached LW. */
    .rept CHR_LOAD_SHIFT-1
    xor     $t0,$s2,$zero
    .endr
chr_shifted_demand:
    xor     $t0,$s2,$zero       /* Swap with the sham or read for the translated visit. */
    .rept CHR_POST_CLOCK-CHR_LOAD_CLOCK-CHR_LOAD_SHIFT-1
    xor     $t0,$s2,$zero
    .endr
    mfc0    $a2,$9
    .rept CHR_TERMINAL_CLOCK-CHR_POST_CLOCK-1
    xor     $t0,$s2,$zero
    .endr
    mfc0    $a3,$9
    .rept CHR_DRAIN_CLOCK-CHR_TERMINAL_CLOCK-1
    nop
    .endr
    mfc0    $a1,$9
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
    sync
    check_tags $s5

    /* Consume the read result only after closure. RI/VI observations
       also follow the closing triplet and the second cache check. */
    sw      $v0,SCR_RI($s0)
    sw      $t3,SCR_OPEN($s0)
    sw      $t4,SCR_OPEN+4($s0)
    sw      $t5,SCR_OPEN+8($s0)
    sw      $t6,SCR_CLOSE($s0)
    sw      $t7,SCR_CLOSE+4($s0)
    sw      $t8,SCR_CLOSE+8($s0)
    sw      $s4,SCR_EDGE($s0)
    sw      $s5,SCR_EDGE+4($s0)
    sw      $s6,SCR_PRIMED($s0)
    sw      $t9,SCR_SEED($s0)
    sw      $v1,SCR_LATE($s0)
    sw      $a2,SCR_EARLY($s0)
    sw      $a3,SCR_COPY($s0)
    sw      $a1,SCR_GPR($s0)
    ori     $t1,$zero,SCR_TAG
    sw      $t1,SCR_MARKER($s0)
    lui     $t0,0xa470
    lw      $t1,16($t0)
    sw      $t1,SCR_RI+4($s0)
    lui     $t0,0xa440
    lw      $t1,0($t0)
    sw      $t1,SCR_VI($s0)
    ori     $t1,$zero,1
    sw      $t1,SCR_DONE($s0)
.Lrestore:
    mtc0    $s1,$28
    mtc0    $a0,$29
    move    $t0,$s0
    ld      $s0,SCR_SAVED+8($t0)
    ld      $s1,SCR_SAVED+16($t0)
    ld      $s2,SCR_SAVED+24($t0)
    ld      $s3,SCR_SAVED+32($t0)
    ld      $s4,SCR_SAVED+40($t0)
    ld      $s5,SCR_SAVED+48($t0)
    ld      $s6,SCR_SAVED+56($t0)
    jr      $ra
     nop
    .org chr_image+CHR_IMAGE_BYTES
chr_lw:
    lw      $v0,0($s2)
    .set pop
