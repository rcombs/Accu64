#include "sp_absent_mix_layout.h"
#include "sp_dram_register_return_layout.h"
#include "cpu/count_phase_gate.inc"

    .set noreorder
    .set nomacro
    .section .rodata.accu64.after_scopes.final.8.sp_dram_register_return,"a",@progbits
    .balign 32
    .globl mrg_image,mrg_set_first,mrg_set_second,mrg_lw_first,mrg_lw_second
    .globl mrg_clear_first,mrg_clear_second,mrg_ops
mrg_image:
    lw    $a1,MRG_TARGET($a0)
    lw    $a2,MRG_SHAM_VALUE($a0)
    lw    $t1,MRG_SET($a0)
    lw    $t2,MRG_CLEAR($a0)
    lui   $t0,0xa430
    /* VR4300 manual §6.3.3. The 3/5/3 slot spacings are Count-half
       witnesses for cached issue. SP fetch adds observable stalls. */
    mfc0  $k0,$9
    nop
    nop
    mfc0  $k1,$9
    nop
    nop
    nop
    nop
    mfc0  $t4,$9
mrg_set_first:
    .rept 7
    or    $zero,$t1,$zero
    .endr
mrg_lw_first:
    or    $v0,$a2,$zero
    or    $v1,$v0,$zero
    mfc0  $t5,$9
    nop
    nop
    mfc0  $t6,$9
mrg_clear_first:
    or    $zero,$t2,$zero
mrg_set_second:
    .rept 7
    or    $zero,$t1,$zero
    .endr
mrg_lw_second:
    or    $v0,$a2,$zero
    or    $t9,$v0,$zero
    mfc0  $t7,$9
    nop
    nop
    mfc0  $t8,$9
mrg_clear_second:
    or    $zero,$t2,$zero
    /* VR4300 SYNC is a compatibility slot. The dependent MI readback
       checks ordering and the restored gate. */
    sync
    lw    $v0,0($t0)
    or    $v0,$v0,$zero
    mfc0  $t2,$9
    sw    $k0,MRG_OPEN($a0)
    sw    $k1,MRG_OPEN+4($a0)
    sw    $t4,MRG_OPEN+8($a0)
    sw    $t5,MRG_FIRST($a0)
    sw    $t6,MRG_FIRST+4($a0)
    sw    $t7,MRG_SECOND($a0)
    sw    $t8,MRG_SECOND+4($a0)
    sw    $t2,MRG_ORDERED($a0)
    sw    $v1,MRG_VALUES($a0)
    sw    $t9,MRG_VALUES+4($a0)
    sw    $v0,MRG_MI($a0)
    sw    $t3,MRG_RELEASE($a0)
    sw    $a3,MRG_RELEASE+4($a0)
    dsrl32 $v1,$v1,0
    sw    $v1,MRG_HIGH($a0)
    dsrl32 $t9,$t9,0
    sw    $t9,MRG_HIGH+4($a0)
    ori   $v0,$zero,MRG_GUARD_VALUE
    jr    $ra
     sw   $v0,MRG_GUARD($a0)
    /* The pair scope can move the entire second gate, load and
       observation block while preserving its internal slot spacings. */
    .org mrg_image + MRG_CODE_BYTES - 4 * MRG_PAIR_SPACING
    .org mrg_image + MRG_CODE_BYTES
mrg_ops:
    sw    $t1,0($t0)
    sw    $t2,0($t0)
    lw    $v0,0($a1)
    lbu   $v0,0($a1)
    lhu   $v0,0($a1)
    lwu   $v0,0($a1)

    .balign 32
    .globl mrg_phase_launch
mrg_phase_launch:
    /* The shared RI gate has acquired the BANK edge and warmed this
       landing's first eight lines. Finish warming before phase selection. */
    lui     $t0,%hi(MRG_PHASE_CODE)
    addiu   $t0,$t0,%lo(MRG_PHASE_CODE)
    cache   0x14,0x100($t0)
    cache   0x14,0x120($t0)
    cache   0x14,0x140($t0)
    cache   0x14,0x160($t0)
    lw      $a2,MRG_LAUNCH_ENTRY($a3)
    lw      $a1,MRG_LAUNCH_ORIGIN($a3)
    lw      $a3,MRG_LAUNCH_PHASE($a3)
    srl     $t0,$a2,29
    xori    $t0,$t0,4
    bnez    $t0,2f
     or     $t0,$a2,$zero
    addiu   $t1,$t0,MRG_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
2:  or      $t1,$ra,$zero
    bal     3f
     nop
3:  addiu   $t9,$ra,4f-3b
    or      $ra,$t1,$zero
    /* The shared gate targets the last read of a 3/5 opening triplet.
       Advance its target by two residues to phase the first read here. */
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
     nop
    .org mrg_phase_launch + MRG_PHASE_CODE_BYTES
