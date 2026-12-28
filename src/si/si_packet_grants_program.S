#include "si_packet_grants_layout.h"
#include "cpu/count_phase_gate.inc"

#ifdef SPX_IMAGE
#define spg_start spx_start
#define spg_end spx_end
#define spg_seed spx_seed
#define spg_si spx_si
#define spg_sp spx_sp
#define spg_word spx_word
#define spg_qword spx_qword
#define spg_terminal spx_terminal
    .section .rodata.si_packet_grants_sample_image,"a",@progbits
#else
    .section .rodata.si_packet_grants_image,"a",@progbits
#endif
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl spg_start,spg_end,spg_seed,spg_si,spg_sp,spg_word,spg_qword,spg_terminal
spg_start:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    move    $s0,$a0
    li      $t0,SPG_CODE
    addiu   $t1,$t0,spg_end-spg_start
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    move    $t0,$s0
    addiu   $t1,$s0,SPG_CLOCK_BYTES
2:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    sltu    $t2,$t0,$t1
    bnez    $t2,2b
     nop
    lui     $s1,0xa480
    lui     $s2,0xa404
    lui     $s3,0xa430
    lui     $t6,0xa470
    li      $s6,SPG_PIF
    lw      $s4,SPG_ORIGIN($s0)
    lw      $t5,SPG_SEED($s0)
    sw      $t5,0($s1)
    sync

    /* An RI read can postpone a BANK change. Leave a register-only
       gap between polls and require a low observation before rising. */
    lui     $t5,1
    ori     $a1,$zero,1
    mfc0    $s7,$9
    addiu   $s7,$s7,12000
3:  mfc0    $t0,$9
    lw      $t1,16($t6)
    mfc0    $t2,$9
    and     $t3,$t1,$t5
    beqz    $a1,4f
     nop
    b       5f
     nop
4:  bnez    $t3,6f
     nop
5:  move    $a1,$t3
    move    $a2,$t0
    subu    $t4,$t2,$s7
    bgez    $t4,.Lreturn
     nop
    .rept 40
    nop
    .endr
    b       3b
     nop
6:  sw      $a2,SPG_RI_LO($s0)
    sw      $t2,SPG_RI_HI($s0)
    sw      $t1,SPG_RI_VALUE($s0)
    lui     $t6,0xa440
    lw      $t0,16($t6)
    sw      $t0,SPG_BEAM($s0)
    addiu   $t2,$t2,192
7:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,7b
     nop
    li      $t9,SPG_CODE
    addiu   $t9,$t9,.Lseed_runway-spg_start+20
    move    $a3,$zero
    accu_count_phase_jump $s4
.Lseed_runway:
    .rept 5
    nop
    .endr
    b       .Lseed_issue
     nop
.Lseed_issue:
    /* Count increments at half PClock (VR4300 User's Manual §6.3.3). */
    mfc0    $t0,$9
spg_seed:
    sw      $s6,16($s1)
    sync
    mfc0    $t1,$9
    sw      $t0,SPG_SEED_OPEN($s0)
    sw      $t1,SPG_SEED_CLOSE($s0)
    addiu   $s7,$t1,12000
    move    $t3,$t1
    move    $t4,$t1
8:  mfc0    $t0,$9
    lw      $t5,8($s3)
    mfc0    $t1,$9
    andi    $t5,$t5,2
    bnez    $t5,9f
     subu   $t2,$t1,$s7
    move    $t3,$t0
    bltz    $t2,8b
     move   $t4,$t1
    b       .Lreturn
     nop
9:  sw      $t3,SPG_PRE_MISS_LO($s0)
    sw      $t4,SPG_PRE_MISS_HI($s0)
    sw      $t0,SPG_PRE_IRQ_LO($s0)
    sw      $t1,SPG_PRE_IRQ_HI($s0)
    sw      $zero,24($s1)
    lw      $t2,SPG_PACKET($s0)
    sw      $t2,0($s1)
    sync
    addiu   $s5,$t1,512
    sw      $s5,SPG_ANCHOR($s0)

    lw      $s7,SPG_COUNT($s0)
    sll     $s7,$s7,5
    addu    $s7,$s7,$s0
    move    $s4,$s0
.Lnext:
    beq     $s4,$s7,.Ltail
     nop
    lw      $t6,SPG_STEP_AGE($s4)
    lw      $t5,SPG_STEP_OP($s4)
    lw      $t2,SPG_STEP_ADDR($s4)
    addu    $t6,$t6,$s5
10: mfc0    $t7,$9
    subu    $t7,$t7,$t6
    bltz    $t7,10b
     move   $v0,$zero
    beqz    $t5,.Lsi
     addiu  $t7,$t5,-SPG_SP
    beqz    $t7,.Lsp
     addiu  $t7,$t5,-SPG_WORD
    beqz    $t7,.Lword
     addiu  $t7,$t5,-SPG_QWORD
    beqz    $t7,.Lqword
     mfc0   $t0,$9
#ifdef SPX_IMAGE
    addiu   $t7,$t5,-SPG_WRITE
    beqz    $t7,.Lwrite
     addiu  $t7,$t5,-SPG_WRITE_STATUS
    beqz    $t7,.Lwrite
     nop
#endif
    b       .Lsave
     mfc0   $t1,$9
#ifdef SPX_IMAGE
.Lwrite:
    /* The DMA Length Register starts an eight-byte linear transfer
       (RSP Programmer's Guide, DMA Interface Registers, pp. 82-84). */
    ori     $t1,$zero,7
    mfc0    $t0,$9
    .globl spx_write
spx_write:
    sw      $t1,12($s2)
    sync
    addiu   $t7,$t5,-SPG_WRITE_STATUS
    bnez    $t7,.Lsave
     mfc0   $t1,$9
    /* The independent STATUS visitor uses its adjacent row slot.
       Close the offer and enter the read before logging either sample. */
    mfc0    $t6,$9
    lw      $v0,16($s2)
    or      $v0,$v0,$zero
    mfc0    $t7,$9
    sw      $t0,SPG_STEP_OPEN($s4)
    sw      $t1,SPG_STEP_CLOSE($s4)
    sw      $t6,SPG_STEP_BYTES+SPG_STEP_OPEN($s4)
    sw      $t7,SPG_STEP_BYTES+SPG_STEP_CLOSE($s4)
    sw      $v0,SPG_STEP_BYTES+SPG_STEP_LO($s4)
    b       .Lnext
     addiu  $s4,$s4,2*SPG_STEP_BYTES
#endif
.Lsi:
    mfc0    $t0,$9
spg_si:
    sw      $s6,0($t2)
    sync
    b       .Lsave
     mfc0   $t1,$9
.Lsp:
    ori     $t1,$zero,7
    mfc0    $t0,$9
spg_sp:
    sw      $t1,8($s2)
    sync
    b       .Lsave
     mfc0   $t1,$9
.Lword:
    mfc0    $t0,$9
spg_word:
    lw      $v0,0($t2)
    or      $v0,$v0,$zero
    b       .Lsave
     mfc0   $t1,$9
.Lqword:
spg_qword:
    ld      $v0,0($t2)
    or      $v0,$v0,$zero
    mfc0    $t1,$9
.Lsave:
    sw      $t0,SPG_STEP_OPEN($s4)
    sw      $t1,SPG_STEP_CLOSE($s4)
    dsrl32  $t3,$v0,0
    sw      $t3,SPG_STEP_HI($s4)
    sw      $v0,SPG_STEP_LO($s4)
    b       .Lnext
     addiu  $s4,$s4,SPG_STEP_BYTES

.Ltail:
    lw      $t6,SPG_TAIL_AGE($s0)
    lw      $t7,SPG_TAIL_BUSY($s0)
    addiu   $t2,$s3,8
    ori     $t5,$zero,2
    ori     $t4,$zero,2
    beqz    $t7,11f
     addu   $t6,$t6,$s5
    addiu   $t2,$s1,24
    ori     $t5,$zero,3
    move    $t4,$zero
11: mfc0    $t0,$9
    subu    $t7,$t0,$t6
    bltz    $t7,11b
     nop
    addiu   $t6,$s5,25000
    move    $a0,$zero
    move    $a1,$zero
12: mfc0    $t0,$9
spg_terminal:
    lw      $v0,0($t2)
    mfc0    $t1,$9
    and     $t7,$v0,$t5
    beq     $t7,$t4,13f
     subu   $t7,$t1,$t6
    move    $a0,$t0
    bltz    $t7,12b
     move   $a1,$t1
    b       .Lreturn
     nop
13: sw      $a0,SPG_TAIL_MISS_LO($s0)
    sw      $a1,SPG_TAIL_MISS_HI($s0)
    sw      $t0,SPG_TAIL_OPEN($s0)
    sw      $t1,SPG_TAIL_CLOSE($s0)
    sw      $v0,SPG_TAIL_VALUE($s0)
    ori     $t0,$zero,1
    sw      $t0,SPG_DONE($s0)
.Lreturn:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .balign 32
spg_end:
    .set pop
