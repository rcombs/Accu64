#include "pi_busy_opcode_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.pi_busy_opcode_runner,"a",@progbits
    .balign 32
    .globl pba_runner, pba_end, pba_branch, pba_redirect, pba_hot, pba_load
pba_runner:
    daddiu  $sp,$sp,-32
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    move    $s0,$a0
    li      $s1,PBA_ENTRY
    li      $t0,PBA_CODE
    addiu   $t1,$t0,pba_end-pba_runner
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    cache   0x14,0($s1)
    /* The caller warms the odd page for the two cached controls.
       An uncached cartridge page must never be warmed as an I line. */
    lw      $a0,PBA_TARGET($s0)
    lw      $a1,PBA_SOURCE($s0)
    lw      $a2,PBA_OFFER($s0)
    lw      $a3,PBA_PHASE($s0)
    lw      $s2,PBA_DELAY($s0)
    lw      $k1,PBA_ORIGIN($s0)
    sru_refresh_poll
    beqz    $v1,.Lexit
     nop
    sw      $v0,PBA_BANK($s0)
    sw      $t7,PBA_BANK+4($s0)
    lw      $t6,16($t9)
    sw      $t6,PBA_BANK+8($s0)
    addiu   $t7,$t7,PBA_AGE
2:  mfc0    $t0,$9
    subu    $t0,$t0,$t7
    bltz    $t0,2b
     nop
    li      $t9,PBA_CODE
    addiu   $t9,$t9,.Lrunway-pba_runner+20
    accu_count_phase_jump $k1
.Lrunway:
    .space  20,0
    b       .Lstart
     nop
.Lstart:
    /* VR4300 UM §6.3.3. The two outer triplets resolve PClock halves. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    sw      $a2,0($a0)
3:  addiu   $s2,$s2,-1
    bgtz    $s2,3b
     nop
    ori     $v0,$zero,PBA_SENTINEL
    mfc0    $t3,$9
    jalr    $s1
     nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    /* PI sampling follows both closing stamps. No status observer
       can hold the PI offer earlier in this same visit. */
    lui     $t9,0xa460
    mfc0    $t7,$9
    lw      $a0,16($t9)
    mfc0    $t8,$9
    lw      $a1,4($t9)
    lui     $a2,0xa430
    lw      $a2,8($a2)
    sw      $t0,PBA_OPEN($s0)
    sw      $t1,PBA_OPEN+4($s0)
    sw      $t2,PBA_OPEN+8($s0)
    sw      $t3,PBA_JUMP($s0)
    sw      $t4,PBA_CLOSE($s0)
    sw      $t5,PBA_CLOSE+4($s0)
    sw      $t6,PBA_CLOSE+8($s0)
    sw      $v0,PBA_VALUE($s0)
    sw      $a0,PBA_STATUS($s0)
    sw      $a1,PBA_CURSOR($s0)
    sw      $a2,PBA_IRQ($s0)
    sw      $t7,PBA_SAMPLE($s0)
    sw      $t8,PBA_SAMPLE+4($s0)
    ori     $t0,$zero,1
    sw      $t0,PBA_DONE($s0)
.Lexit:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    jr      $ra
     daddiu $sp,$sp,32
    .balign 32
pba_end:
pba_branch:
    nop
    jr      $ra
pba_redirect:
    jr      $ra
     nop
pba_hot:
    ori     $v0,$zero,PBA_ROM_TAG
pba_load:
    lw      $v0,0($a1)

    .balign 32
    .globl pba_rom, pba_rom_end
pba_rom:
    /* The first aligned subpage contains just the safe delay opcode.
       The page two further on has a distinct read-only DMA payload. */
    .rept   2048
    .word   PBA_ROM_WORD
    .endr
    .rept   2048
    .word   PBA_DMA_WORD
    .endr
pba_rom_end:
    .set pop
