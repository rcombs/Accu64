#include "sp_mode_read_layout.h"

    .set noreorder
    .set nomacro
    .section .rodata.accu64.after_scopes.final.sp_mode_read,"a",@progbits
    .balign 32
    .globl accu_sp_mode_read,accu_sp_mode_read_early,accu_sp_mode_read_late
    .globl accu_sp_mode_read_load,accu_sp_mode_read_clear,accu_sp_mode_read_ops
accu_sp_mode_read:
    /* All plan loads precede the opening Count. Only registers are live
       between the MI select and the explicit restoring readback. */
    lw    $a1,MODE_READ_TARGET($a0)
    lw    $a2,MODE_READ_SHAM_VALUE($a0)
    lw    $a3,MODE_READ_BYTE_ADDR($a0)
    lw    $t1,MODE_READ_CMD_SET($a0)
    lw    $t2,MODE_READ_CMD_CLEAR($a0)
    lw    $t3,MODE_READ_BYTE_VALUE($a0)
    lui   $t0,0xa430
    mfc0  $t4,$9
    nop
    nop
accu_sp_mode_read_early:
    or    $zero,$t1,$zero
    .rept 5
    or    $zero,$zero,$zero
    .endr
accu_sp_mode_read_late:
    or    $zero,$t1,$zero
accu_sp_mode_read_load:
    or    $v0,$a2,$zero
    or    $v1,$v0,$zero
    mfc0  $t5,$9
    nop
    nop
accu_sp_mode_read_clear:
    or    $zero,$t2,$zero
    /* SYNC occupies a slot. The dependent MI readback establishes
       restoration, since VR4300 §16 defines SYNC as a NOP. */
    sync
    lw    $t7,0($t0)
    or    $t8,$t7,$zero
    mfc0  $t6,$9
    nop
    nop
    sw    $t4,MODE_READ_OPEN($a0)
    sw    $t5,MODE_READ_RETURNED($a0)
    sw    $t6,MODE_READ_ORDERED($a0)
    sw    $v1,MODE_READ_VALUE($a0)
    sw    $t8,MODE_READ_MI($a0)
    ori   $t7,$zero,0x4d52
    sw    $t7,MODE_READ_GUARD($a0)
    jr    $ra
     nop
    .org accu_sp_mode_read + MODE_READ_CODE_BYTES

accu_sp_mode_read_ops:
    sw    $t1,0($t0)
    sw    $t2,0($t0)
    lw    $v0,0($a1)
    sb    $t3,0($a3)
    lbu   $v0,0($a1)
