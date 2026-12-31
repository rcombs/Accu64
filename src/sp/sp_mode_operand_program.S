#include "sp_absent_mix_layout.h"
#include "sp_dram_register_return_layout.h"
#include "sp_mode_operand_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.sp_mode_operand,"a",@progbits
    .balign 32
    .globl mop_image, mop_store_first, mop_store_second, mop_load_first, mop_load_second
    .globl mop_consume_first, mop_consume_second, mop_cut_first, mop_cut_second, mop_ops
    .macro mop_open
    lw      $a1,MOP_TARGET($a0)
    lw      $a2,MOP_SHAM_VALUE($a0)
    lw      $t1,MOP_STORE_VALUE($a0)
    lw      $t2,MOP_CLEAR($a0)
    lw      $t0,MOP_STORE_ADDR($a0)
    /* Keep both demand slots at MRG1's offsets. VR4300 UM §6.3.3
       describes Count's half-rate clock. The cached release and
       return resolve its half even when this body fetches from SP. */
    mfc0    $k0,$9
    nop
    nop
    mfc0    $k1,$9
    nop
    nop
    nop
    nop
    mfc0    $t4,$9
    .endm
mop_image:
    mop_open
mop_store_first:
    .rept 7
    or      $zero,$t1,$zero
    .endr
mop_load_first:
    or      $v0,$a2,$zero
mop_consume_first:
    or      $v1,$v0,$zero
    nop
    mfc0    $t5,$9
mop_cut_first:
    nop
    nop
    /* Equal restore slots in all variants remove MI_UPPER before
       the next command. Repeat and INIT are never set by this body. */
    sw      $t2,0($t6)
mop_store_second:
    .rept 7
    or      $zero,$t1,$zero
    .endr
mop_load_second:
    or      $v0,$a2,$zero
mop_consume_second:
    or      $t9,$v0,$zero
    nop
    mfc0    $t7,$9
mop_cut_second:
    nop
    nop
    sw      $t2,0($t6)
    sync
    lw      $v0,0($t6)
    or      $v0,$v0,$zero
    mfc0    $t1,$9
    jr      $t8
     nop
    .org mop_image + MOP_IMAGE_BYTES
mop_ops:
    sw      $t1,0($t0)
    lw      $v0,0($a1)
    jr      $t8

    .macro mop_close consumer=0,demand=0
    mfc0    $a1,$9
    nop
    nop
    mfc0    $a2,$9
    nop
    nop
    mfc0    $t0,$9
    sw      $a1,MOP_CLOSE($a0)
    sw      $a2,MOP_CLOSE+4($a0)
    sw      $t0,MOP_CLOSE+8($a0)
    .if \demand
    lw      $t7,MFD_LINE($a0)
    beqz    $t7,.Lmfd_tail\@
     nop
    cache   0x04,0($t7)
    nop
    nop
    mfc0    $t7,$28
    nop
    nop
    sw      $t7,MFD_TAG_AFTER($a0)
.Lmfd_tail\@:
    .endif
    .if \consumer
    sw      $t9,MOP_MI($a0)
    .else
    sw      $v0,MOP_MI($a0) /* Readback at the restore cut. */
    .endif
    /* Prefix cuts return here before the body's restore. Verify
       the actual MI state before writing the uncached SP ledger. */
    sw      $t2,0($t6)
    sync
    .if \consumer
    lw      $a1,0($t6)
    or      $a1,$a1,$zero
    .else
    lw      $v0,0($t6)
    or      $v0,$v0,$zero
    .endif
    sw      $k0,MOP_OPEN($a0)
    sw      $k1,MOP_OPEN+4($a0)
    sw      $t4,MOP_OPEN+8($a0)
    sw      $t3,MOP_RELEASE($a0)
    sw      $a3,MOP_RELEASE+4($a0)
    sw      $t5,MOP_FIRST($a0)
    sw      $t7,MOP_PAIR($a0)
    sw      $t1,MOP_ORDERED($a0)
    .if \consumer
    /* Export the original LW after the cached timing triplet, even
       when the measured body had no dependency on that register. */
    sw      $v0,MOP_VALUES($a0)
    sw      $v1,MOP_VALUES+4($a0)
    .else
    sw      $v1,MOP_VALUES($a0)
    sw      $t9,MOP_VALUES+4($a0)
    .endif
    ori     $v0,$zero,MOP_DONE_VALUE
    jr      $ra
     sw     $v0,MOP_DONE($a0)
    .endm

    .balign 32
    .globl mop_tail
mop_tail:
    mop_close
    .org mop_tail + MOP_TAIL_BYTES

    .balign 32
    .globl mop_user_image, mop_user_store, mop_user_load, mop_user_slots, mop_user_cut, mop_user_ops, mop_user_tail
    .globl mop_user_open_last, mop_user_first_stamp
mop_user_image:
    mop_open
mop_user_store:
    .set mop_user_open_last,mop_user_store-4
    .rept 7
    or      $zero,$t1,$zero
    .endr
mop_user_load:
    or      $v0,$a2,$zero
mop_user_slots:
    .rept 4
    or      $zero,$a2,$zero
    .endr
mop_user_first_stamp:
    mfc0    $t5,$9
mop_user_cut:
    nop
    nop
    sw      $t2,0($t6)
    sync
    lw      $t9,0($t6)
    or      $t9,$t9,$zero
    mfc0    $t1,$9
    jr      $t8
     nop
    .org mop_user_image + MOP_IMAGE_BYTES
mop_user_ops:
    or      $v1,$v0,$zero
    lw      $v1,0($v0)

    .balign 32
mop_user_tail:
    mop_close 1
    .org mop_user_tail + MOP_TAIL_BYTES

    .balign 32
    .globl mfd_tail
mfd_tail:
    mop_close 1,1
    .org mfd_tail + MFD_TAIL_BYTES

    .macro mop_phase name,address,tail,demand=0
    .balign 32
\name:
    /* The common MIX launcher has bracketed BANK. Warm the whole
       landing, including the return path, before choosing the phase. */
    lui     $t0,%hi(\address)
    cache   0x14,%lo(\address+0x100)($t0)
    cache   0x14,%lo(\address+0x120)($t0)
    cache   0x14,%lo(\address+0x140)($t0)
    cache   0x14,%lo(\address+0x160)($t0)
    .if \demand
    cache   0x14,%lo(\address+0x180)($t0)
    cache   0x14,%lo(\address+0x1a0)($t0)
    cache   0x14,%lo(\address+0x1c0)($t0)
    cache   0x14,%lo(\address+0x1e0)($t0)
    .endif
    .if (\tail >> 16) != (\address >> 16)
    .error "MOP timing tail and launcher must share the address high half"
    .endif
    addiu   $t8,$t0,%lo(\tail)
    cache   0x14,0($t8)
    cache   0x14,0x20($t8)
    cache   0x14,0x40($t8)
    cache   0x14,0x60($t8)
    .if \demand
    cache   0x14,0x80($t8)
    cache   0x14,0xa0($t8)
    .endif
    lw      $t2,MIX_GATE_EDGE_HI($a3)
    lw      $a2,MRG_LAUNCH_ENTRY($a3)
    lw      $a1,MRG_LAUNCH_ORIGIN($a3)
    lw      $a3,MRG_LAUNCH_PHASE($a3)
    srl     $t0,$a2,29
    xori    $t0,$t0,4
    bnez    $t0,2f
     or     $t0,$a2,$zero
    addiu   $t1,$t0,MOP_IMAGE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    .if \demand
    lw      $t5,MFD_LINE($a0)
    beqz    $t5,2f
     lw     $t6,MFD_COLD($a0)
    beqz    $t6,.Lmfd_probe\@
     nop
    cache   0x10,0($t5)
    nop
    nop
.Lmfd_probe\@:
    cache   0x04,0($t5)
    nop
    nop
    mfc0    $t5,$28
    nop
    nop
    sw      $t5,MFD_TAG_BEFORE($a0)
    .endif
2:  addiu   $t2,$t2,MOP_BANK_RELEASE
6:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,6b
     nop
    or      $t1,$ra,$zero
    bal     3f
     nop
3:  addiu   $t9,$ra,4f-3b
    or      $ra,$t1,$zero
    addiu   $a3,$a3,2
    accu_count_phase_jump $a1
    .rept 5
    nop
    .endr
4:  b       5f
     nop
5:  mfc0    $t3,$9
    nop
    nop
    mfc0    $a3,$9
    jr      $a2
     lui    $t6,0xa430
    .endm

    .globl mop_phase_launch, mfd_phase_launch
    mop_phase mop_phase_launch,MRG_PHASE_CODE,MOP_TAIL
    /* The extended drain image shares only the padded end of this slot. */
    .org mop_phase_launch + MOP_PHASE_LIVE_BYTES
    .org mop_phase_launch + MRG_PHASE_CODE_BYTES
    mop_phase mfd_phase_launch,MFD_PHASE_CODE,MFD_TAIL,1
    .org mfd_phase_launch + MFD_PHASE_BYTES
    .set pop
