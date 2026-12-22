#include "rdp_texture_rows_layout.h"

    .set noreorder
    .set noat
    .set mips3
    .section .rodata.accu64.after_scopes.final.3.rdp_texture_rows,"a",@progbits
    .balign 32
    .globl accu_rdp_texture_rows_code, accu_rdp_texture_rows_end
/* Fixed scratch entry, a0: staged plan and output. Only the common END
 * records go to RDRAM before the last sample. Terminal polling is register-only. */
accu_rdp_texture_rows_code:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $ra,56($sp)
    bal     1f
     nop
1:  addiu   $t0,$ra,.Ltimed-1b
    addiu   $t1,$ra,accu_rdp_texture_rows_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    lw      $s0,ROW_EPOCH($a0)
    lui     $s1,0xa410
    lui     $s2,0xa430
    lw      $s3,ROW_ENDS+8($a0)
    lw      $s4,ROW_ENDS+12($a0)
    lw      $t0,ROW_START($a0)
    sw      $t0,0($s1)
    sync
    b       .Ltimed
     nop

    .macro wait target
1:  mfc0    $t0,$9
    subu    $t0,$t0,$s0
    sltu    $t1,$t0,\target
    bnez    $t1,1b
     nop
    .endm

    .macro end_offer index, value
    mfc0    $t3,$9
    sw      \value,4($s1)
    sync
    mfc0    $t4,$9
    subu    $t3,$t3,$s0
    subu    $t4,$t4,$s0
    sw      $t3,ROW_OFFERS+8*\index($a0)
    sw      $t4,ROW_OFFERS+8*\index+4($a0)
    .endm

    .balign 32
.Ltimed:
    addiu   $s5,$zero,ROW_FIRST
    lw      $t2,ROW_ENDS($a0)
    wait    $s5
    end_offer 0,$t2
    addiu   $s5,$zero,ROW_BURST
    lw      $t2,ROW_ENDS+4($a0)
    wait    $s5
    end_offer 1,$t2
    addiu   $s5,$zero,ROW_PREFIX
    wait    $s5
    end_offer 2,$s3
    move    $a1,$t3            /* Prefix last negative and first positive. */
    move    $a2,$zero
    addiu   $s5,$zero,ROW_PREFIX+ROW_STEP
.Lprefix_wait:
    wait    $s5
    mfc0    $t2,$9
    lw      $t3,8($s1)
    mfc0    $t4,$9
    sltu    $t5,$t3,$s3
    beqz    $t5,.Lprefix_ready
     subu   $t4,$t4,$s0
    subu    $a1,$t2,$s0
    addiu   $s5,$s5,ROW_STEP
    sltiu   $t5,$s5,ROW_SUFFIX-ROW_STEP
    bnez    $t5,.Lprefix_wait
     nop
    b       .Lcut
     nop
.Lprefix_ready:
    move    $a2,$t4
.Lcut:
    addiu   $s5,$zero,ROW_SUFFIX-ROW_STEP
    wait    $s5
    mfc0    $t2,$9
    lw      $t3,8($s1)
    lw      $t4,4($s1)
    lw      $t5,12($s1)
    lw      $t6,8($s2)
    lui     $t7,0xa440
    lw      $t7,16($t7)
    mfc0    $t8,$9
    subu    $t2,$t2,$s0
    subu    $t8,$t8,$s0
    addiu   $s5,$zero,ROW_SUFFIX
    wait    $s5
    mfc0    $t0,$9
    sw      $s4,4($s1)
    sync
    mfc0    $t1,$9
    subu    $t0,$t0,$s0
    subu    $t1,$t1,$s0
    sw      $t0,ROW_OFFERS+24($a0)
    sw      $t1,ROW_OFFERS+28($a0)
    sw      $t2,ROW_CUT($a0)
    sw      $t8,ROW_CUT+4($a0)
    sw      $t4,ROW_CUT+8($a0)
    sw      $t3,ROW_CUT+12($a0)
    sw      $t5,ROW_CUT+16($a0)
    sw      $t6,ROW_CUT+20($a0)
    sw      $t7,ROW_CUT+24($a0)
    bnez    $a2,.Lpost_setup
     nop
    sltu    $t5,$t3,$s3
    beqzl   $t5,.Lpost_setup
     move   $a2,$t8
    move    $a1,$t2
.Lpost_setup:
    move    $a3,$t0            /* Terminal CURRENT lower and upper stamps. */
    move    $v0,$zero
    move    $v1,$t2            /* Raw MI.DP lower and upper stamps. */
    move    $s6,$zero
    move    $t9,$zero          /* Raw MI at assertion. */
    addiu   $s5,$s5,ROW_STEP
.Lpost_wait:
    wait    $s5
    bnez    $v0,.Lirq
     nop
    mfc0    $t2,$9
    lw      $t3,8($s1)
    mfc0    $t4,$9
    subu    $t2,$t2,$s0
    subu    $t4,$t4,$s0
    bnez    $a2,.Lterminal
     sltu   $t5,$t3,$s3
    beqzl   $t5,.Lterminal
     move   $a2,$t4
    move    $a1,$t2
.Lterminal:
    beql    $t3,$s4,.Lirq
     move   $v0,$t4
    move    $a3,$t2
.Lirq:
    bnez    $s6,.Lcheck
     nop
    mfc0    $t2,$9
    lw      $t5,8($s2)
    mfc0    $t4,$9
    andi    $t6,$t5,0x20
    subu    $t4,$t4,$s0
    beqz    $t6,.Lnegative
     nop
    move    $s6,$t4
    b       .Lcheck
     move   $t9,$t5
.Lnegative:
    subu    $v1,$t2,$s0
.Lcheck:
    beqz    $v0,.Lcontinue
     nop
    bnez    $s6,.Ldone
     nop
.Lcontinue:
    addiu   $s5,$s5,ROW_STEP
    li      $t0,ROW_LIMIT
    sltu    $t0,$s5,$t0
    bnez    $t0,.Lpost_wait
     nop
.Ldone:
    sw      $a1,ROW_PREFIX_EDGE($a0)
    sw      $a2,ROW_PREFIX_EDGE+4($a0)
    sw      $a3,ROW_FETCH_EDGE($a0)
    sw      $v0,ROW_FETCH_EDGE+4($a0)
    sw      $v1,ROW_IRQ_EDGE($a0)
    sw      $s6,ROW_IRQ_EDGE+4($a0)
    sw      $t3,ROW_LAST_CURSOR($a0)
    sw      $t9,ROW_IRQ_RAW($a0)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $ra,56($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .balign 32
accu_rdp_texture_rows_end:
