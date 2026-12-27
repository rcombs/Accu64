#include "boot_compare_return_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set noreorder
    .set noat
    .section .rodata.boot_compare_return,"a",@progbits

    .macro bct_stamp first, second, third
    mfc0    \first,$9
    nop
    nop
    mfc0    \second,$9
    nop
    nop
    nop
    nop
    mfc0    \third,$9
    .endm

    .macro bct_emit_runner start, end, preserve
    .balign 32
    .globl \start,\end
\start:
    addiu   $sp,$sp,-48
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    move    $s0,$a0
    move    $a0,$a2
    lui     $s4,0xa400
    ori     $s4,$s4,0x1c00
    bal     .Lbct_here\@
     nop
.Lbct_here\@:
    addiu   $t0,$ra,\start-.Lbct_here\@
    addiu   $t1,$ra,\end-.Lbct_here\@
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sru_refresh_poll 2048,0
    beqz    $v1,.Lbct_done\@
     nop
    sw      $v0,BCT_EDGE($s0)
    sw      $t7,BCT_EDGE+4($s0)
    lw      $t0,16($t9)
    sw      $t0,BCT_RI($s0)
    addiu   $t8,$t7,BCT_BANK_LEAD
2:  mfc0    $t0,$9
    subu    $t0,$t0,$t8
    bltz    $t0,2b
     nop
    addiu   $t9,$ra,.Lbct_pad_end\@-.Lbct_here\@
    accu_count_phase_jump $a1
    .rept 5
    nop
    .endr
.Lbct_pad_end\@:
    b       .Lbct_open\@
     nop

.Lbct_open\@:
    bct_stamp $s1,$s2,$s3
    jalr    $s4
     nop
    .if \preserve
    /* Keep the four IMEM samples in GPRs until all close taps finish. */
    bct_stamp $t4,$t5,$t6
    sw      $t0,BCT_STAMPS($s0)
    sw      $t1,BCT_STAMPS+4($s0)
    sw      $t2,BCT_STAMPS+8($s0)
    sw      $t3,BCT_STAMPS+12($s0)
    .else
    bct_stamp $t0,$t1,$t2
    .endif
    sw      $s1,BCT_OPEN($s0)
    sw      $s2,BCT_OPEN+4($s0)
    sw      $s3,BCT_OPEN+8($s0)
    .if \preserve
    sw      $t4,BCT_CLOSE($s0)
    sw      $t5,BCT_CLOSE+4($s0)
    sw      $t6,BCT_CLOSE+8($s0)
    .else
    sw      $t0,BCT_CLOSE($s0)
    sw      $t1,BCT_CLOSE+4($s0)
    sw      $t2,BCT_CLOSE+8($s0)
    .endif
.Lbct_done\@:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    jr      $ra
     addiu  $sp,$sp,48
    .balign 32
\end:
    .endm

    bct_emit_runner bct_runner, bct_runner_end, 0
    bct_emit_runner bct_tail_runner, bct_tail_runner_end, 1

    .globl bct_imem, bct_imem_end, bct_write_slot, bct_count_write, bct_stores, bct_register_slot
bct_imem:
    /* Mirror BCD1's Stage 1 cut at the same uncached IMEM addresses.
       The only substituted word is the timer write at IMEM +0x18. */
    nop
    nop
    nop
    nop
    mfc0    $t0,$9
    mfc0    $t1,$9
bct_write_slot:
    mtc0    $zero,$11
    mfc0    $t2,$9
    mfc0    $t3,$9
bct_stores:
    sw      $t0,0($a0)
    sw      $t1,4($a0)
    sw      $t2,8($a0)
    sw      $t3,12($a0)
    jr      $ra
     nop
bct_imem_end:
bct_count_write:
    mtc0    $zero,$9
bct_register_slot:
    or      $v1,$zero,$zero
