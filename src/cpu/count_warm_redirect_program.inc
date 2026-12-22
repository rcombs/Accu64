#include "count_warm_redirect_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.count_warm_redirect,"a",@progbits
    .balign 32
    .globl uwr_runner, uwr_outer_open, uwr_outer_close
uwr_runner:
    daddiu  $sp,$sp,-32
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    move    $s0,$a0
    lw      $s1,UWR_ENTRY($s0)
    li      $s2,UWR_RUNNER
    addiu   $s2,$s2,uwr_outer_close-uwr_runner
    li      $t0,UWR_RUNNER
    addiu   $t1,$t0,UWR_RUNNER_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    li      $t0,UWR_TARGET
    cache   0x14,0($t0)
    cache   0x14,32($t0)
    li      $t0,UWR_SOURCE
    cache   0x14,0($t0)
    bal     .Luwr_tags
     addiu  $a0,$s0,UWR_BEFORE

    /* Use the observed rise for a quiet window well inside one
       2,979-Count NTSC refresh opportunity. The launch runway
       varies independently. */
    lui     $v1,0xa470
    lui     $t7,1
    lw      $t1,16($v1)
    mfc0    $t8,$9
    ori     $t6,$zero,UWR_WAIT
    addu    $t8,$t8,$t6
2:  mfc0    $t2,$9
    lw      $t3,16($v1)
    mfc0    $t4,$9
    xor     $t5,$t3,$t1
    bne     $t5,$t7,3f
     and    $t5,$t3,$t7
    bnez    $t5,4f
     nop
3:  subu    $t5,$t4,$t8
    bltz    $t5,2b
     move   $t1,$t3
    b       .Luwr_exit
     nop
4:  sw      $t2,UWR_RI($s0)
    sw      $t4,UWR_RI+4($s0)
    sw      $t3,UWR_RI+8($s0)
    addiu   $t1,$t4,UWR_AGE
    lw      $t9,UWR_DEST($s0)
    ori     $t4,$zero,UWR_SEED
    ori     $t3,$zero,UWR_SEED
    ori     $t2,$zero,UWR_SEED
5:  mfc0    $t5,$9
    subu    $t5,$t5,$t1
    bltz    $t5,5b
     nop

    /* The VR4300 Count runs at half PClock (§6.3.3). The triplets
       recover the exact elapsed CPU clocks at both outer edges. */
    .balign 32
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
uwr_outer_open:
    mfc0    $a3,$9
    jr      $s1
     nop
uwr_outer_close:
    mfc0    $t6,$9
    nop
    nop
    mfc0    $a2,$9
    nop
    nop
    mfc0    $v0,$9
    /* This is the first use of the inner stamp. All field stores
       occur after both outer timestamps. */
    move    $t8,$t4
    sw      $t0,UWR_COUNT($s0)
    sw      $t1,UWR_COUNT+4($s0)
    sw      $a3,UWR_COUNT+8($s0)
    sw      $t6,UWR_COUNT+12($s0)
    sw      $a2,UWR_COUNT+16($s0)
    sw      $v0,UWR_COUNT+20($s0)
    sw      $t4,UWR_INNER($s0)
    sw      $t8,UWR_LATE($s0)
    sw      $t5,UWR_OPEN($s0)
    sw      $a1,UWR_LINK($s0)
    sw      $t3,UWR_DELAY_VALUE($s0)
    sw      $a0,UWR_DEST_VALUE($s0)
    sw      $t2,UWR_ROUTE($s0)
    sw      $t7,UWR_TARGET_VALUE($s0)
    lw      $t0,16($v1)
    sw      $t0,UWR_RI+12($s0)
    bal     .Luwr_tags
     addiu  $a0,$s0,UWR_AFTER
    ori     $t0,$zero,1
    sw      $t0,UWR_DONE($s0)
.Luwr_exit:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    jr      $ra
     daddiu  $sp,$sp,32

    .macro uwr_tag displacement,slot
    cache   0x04,\displacement($t0)
    nop
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,\slot($a0)
    .endm
.Luwr_tags:
    li      $t0,UWR_SOURCE
    uwr_tag 0,0
    li      $t0,UWR_TARGET
    uwr_tag 0,4
    uwr_tag 32,8
    jr      $ra
     nop
    .org uwr_runner+UWR_RUNNER_BYTES

    .globl uwr_source, uwr_stamp_opcode, uwr_slot_opcode, uwr_target
    .balign 32
uwr_source:
    .rept 4
    nop
    .endr
    /* §4.2: the JALR and its architectural delay slot stay at the
       same physical addresses for both aliases. The fallback marks
       an unexpected return into the body. */
    jalr    $t9
     nop
    jr      $s2
     xori   $t2,$t2,1
    .if . - uwr_source != UWR_BODY_BYTES
    .error "redirect body must occupy one cache line"
    .endif
uwr_stamp_opcode:
    mfc0    $t4,$9
uwr_slot_opcode:
    ori     $t3,$zero,UWR_SLOT
    .balign 32
uwr_target:
    .rept ICF_PHASES-1
    nop
    .endr
    mfc0    $t5,$9
    move    $a1,$ra
    move    $a0,$t9
    jr      $s2
     ori    $t7,$zero,UWR_TARGET_MARK
    .space UWR_TARGET_BYTES-(.-uwr_target)
    .set pop
