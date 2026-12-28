#include "cart_fetch_cursor_layout.h"
#include "cart_fetch_turnaround_layout.h"
#include "cart_issuer_posting_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.cart_fetch_cursor,"a",@progbits
    .balign 32
    .globl pfc_runner, pfc_jump, pfc_final_read
pfc_runner:
    daddiu  $sp,$sp,-32
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    move    $s0,$a0
    lw      $s1,PFC_SOURCE($s0)
    /* Entry is already in $a1. Save the origin in the old entry-load
       slot to retain the fixed call and observation PCs. */
    move    $k1,$a2
    lw      $a3,PFC_PHASE($s0)
    li      $t0,CPW_CODE
    addiu   $t1,$t0,PFC_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    cache   0x14,PFC_CACHED_OFFSET-PFC_CODE_BYTES($t0)
    cache   0x14,PFC_CACHED_OFFSET-PFC_CODE_BYTES+32($t0)

    lui     $a0,0xa460
    lui     $t0,0xa430
    lw      $t1,4($a0)
    lw      $t2,16($a0)
    lw      $t3,8($t0)
    sw      $t1,PFC_BEFORE($s0)
    sw      $t2,PFC_BEFORE+4($s0)
    sw      $t3,PFC_BEFORE+8($s0)
    lui     $a2,0xa470
    lw      $t5,16($a2)
    mfc0    $t8,$9
    ori     $t7,$zero,VWT_WAIT
    addu    $t8,$t8,$t7
    lui     $t9,1
2:  mfc0    $t2,$9
    lw      $t6,16($a2)
    mfc0    $t3,$9
    xor     $t7,$t5,$t6
    bne     $t7,$t9,3f
     and    $t7,$t6,$t9
    bnez    $t7,4f
     nop
3:  subu    $t7,$t3,$t8
    bltz    $t7,2b
     move   $t5,$t6
    b       .Lpfc_exit
     nop
4:  sw      $t2,PFC_RI($s0)
    sw      $t3,PFC_RI+4($s0)
    sw      $t6,PFC_RI+8($s0)
    addiu   $t3,$t3,VWT_AGE
5:  mfc0    $t8,$9
    subu    $t8,$t8,$t3
    bltz    $t8,5b
     nop
    ori     $v0,$zero,PFC_SENTINEL
    ori     $t8,$zero,PFC_SENTINEL
    move    $v1,$zero
    move    $k0,$zero
    /* The tap scope supplies its measured DPC origin. A zero origin
       keeps the original Count-relative launch for the other scopes. */
    mfc0    $t7,$9
    sltiu   $t7,$t7,-64
    bnez    $t7,7f
     nop
6:  mfc0    $t7,$9
    bltz    $t7,6b
     nop
7:  li      $t9,CPW_CODE
    addiu   $t9,$t9,.Lpfc_phase-pfc_runner+20
    accu_count_phase_jump $k1
.Lpfc_phase:
    .space 20,0
    b       .Lpfc_call
     nop

    .balign 32
.Lpfc_call:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t3,$9
    .rept 8
    nop
    .endr
pfc_jump:
    jalr    $a1
     nop
    mfc0    $k1,$9
    nop
    nop
    mfc0    $a2,$9
    nop
    nop
    mfc0    $a3,$9
pfc_final_read:
    /* Both cursor reads are on the warmed, cached return path.
       Preserve the ROM sample before publishing any trace data. */
    lw      $t4,4($a0)
    lw      $t5,16($a0)
    lw      $t6,4($a0)
    lui     $t7,0xa430
    lw      $t7,8($t7)
    sw      $t0,PFC_OPEN($s0)
    sw      $t1,PFC_OPEN+4($s0)
    sw      $t3,PFC_OPEN+8($s0)
    sw      $v0,PFC_SAMPLE($s0)
    sw      $t8,PFC_SAMPLE+4($s0)
    sw      $v1,PFC_SAMPLE+8($s0)
    sw      $t4,PFC_FINAL($s0)
    sw      $t5,PFC_FINAL+4($s0)
    sw      $t6,PFC_FINAL+8($s0)
    sw      $t7,PFC_FINAL+12($s0)
    sw      $k0,PFC_TAP($s0)
    sw      $k1,PFC_CLOSE($s0)
    sw      $a2,PFC_CLOSE+4($s0)
    sw      $a3,PFC_CLOSE+8($s0)
    ori     $t0,$zero,1
    sw      $t0,PFC_COMPLETE($s0)
.Lpfc_exit:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    jr      $ra
     daddiu  $sp,$sp,32
    .org pfc_runner+PFC_CODE_BYTES

    /* The tap variants replace one existing NOP at the same page offset.
       The original arms provide the cartridge-fetch control. */
    .macro pfc_body probe,branch=0,cart_data=0,tap=0
.Lpfc_body\@:
    ori     $v1,$zero,PFC_COOKIE
    .rept (PFC_EARLY_PC-4)/4
      .if . - .Lpfc_body\@ == \tap
      mfc0  $k0,$9
      .else
      nop
      .endif
    .endr
    .if \cart_data
    lw      $t8,0($s1)
    .elseif \probe == PFC_EARLY_PC
    lw      $v0,4($a0)
    .else
    nop
    .endif
    .rept (PFC_BRANCH_PC-PFC_EARLY_PC-4)/4
      .if . - .Lpfc_body\@ == \tap
      mfc0  $k0,$9
      .else
      nop
      .endif
    .endr
    .if \branch
    bnez    $a0,.Lpfc_return\@
    .else
    nop
    .endif
    .if \probe == PFC_BRANCH_DELAY
    lw      $v0,4($a0)
    .else
    nop
    .endif
    .if \branch
    xori    $v1,$v1,1
    .else
    nop
    .endif
    .if \probe == PFC_BEFORE_JR_PC
    lw      $v0,4($a0)
    .else
    nop
    .endif
.Lpfc_return\@:
    jr      $ra
    .if \probe == PFC_DELAY_PC
    lw      $v0,4($a0)
    .elseif \tap == PFC_DELAY_PC
    mfc0    $k0,$9
    .else
    nop
    .endif
    .if . - .Lpfc_body\@ != CPW_BODY_BYTES
    .error "cartridge cursor worker changed return footprint"
    .endif
    .endm

    .macro pfc_rom_body probe,branch=0,tap=0
    .rept FST_ROM_COPIES
    pfc_body \probe,\branch,0,\tap
    .space FST_ROM_COPY-CPW_BODY_BYTES
    .endr
    .endm

    .balign 32
    .globl pfc_cached_sham, pfc_cached_lw
pfc_cached_sham:
    pfc_body PFC_BEFORE_JR_PC
pfc_cached_lw:
    pfc_body PFC_BEFORE_JR_PC,0,1

    .balign FST_ROM_PAGE
    .globl pfc_bodies, pfc_bodies_end
pfc_bodies:
    pfc_rom_body -1
    pfc_rom_body PFC_EARLY_PC
    pfc_rom_body PFC_BEFORE_JR_PC
    pfc_rom_body PFC_DELAY_PC
    pfc_rom_body -1,1
    pfc_rom_body PFC_BRANCH_DELAY,1
    pfc_rom_body PFC_EARLY_PC,0,20
    pfc_rom_body PFC_EARLY_PC,0,28
    pfc_rom_body PFC_BRANCH_DELAY,1,36
    pfc_rom_body PFC_BRANCH_DELAY,1,60
pfc_bodies_end:
    .set pop
