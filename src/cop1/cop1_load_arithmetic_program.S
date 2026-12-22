#include "cop1_load_arithmetic_layout.h"

    .set push
    .set noreorder
    .set nomacro
    .section .rodata.accu64.after_scopes.final.102.cop1_load_arithmetic,"a",@progbits

    .macro d_tag offset
    cache  0x05,\offset($a0)
    nop
    nop
    mfc0   $t1,$28
    sw     $t1,0($a2)
    addiu  $a2,$a2,4
    .endm

    .balign 32
    .globl cla_image, cla_open, cla_body, cla_arithmetic, cla_close
cla_image:
    or     $a3,$ra,$zero
    or     $t9,$a2,$zero
    bal    1f
     nop
1:  addiu  $t8,$ra,cla_image-1b
    or     $t0,$t8,$zero
    addiu  $t1,$t8,CLA_CODE_BYTES
2:  cache  0x14,0($t0)
    addiu  $t0,$t0,32
    bne    $t0,$t1,2b
     nop
    sync

    /* Keep setup and output cache indices separate from the operand lines. */
    lw     $t0,0($a0)
    mtc1   $t0,$f10
    lw     $t0,16($a0)
    lw     $t0,32($a0)
    lw     $t0,48($a0)
    mtc1   $a1,$f8
    lui    $t0,0x4000
    mtc1   $t0,$f0
    mtc1   $t0,$f2
    mtc1   $t0,$f4
    mtc1   $t0,$f6
    mtc1   $t0,$f12
    ctc1   $zero,$31
    mfc0   $t6,$28
    mfc0   $t7,$29
    bal    .Ld_tags
     addiu $a2,$t9,CLA_D_BEFORE
    bal    .Li_tags
     addiu $a2,$t9,CLA_I_BEFORE
    sync
    addiu  $t0,$zero,CLA_REPEATS
    or     $v0,$zero,$zero

    .org cla_image + CLA_OPEN_OFFSET
cla_open:
    mfc0   $t1,$9
    nop
    nop
    mfc0   $t2,$9
    nop
    nop
    mfc0   $t3,$9
    nop
    .org cla_image + CLA_BODY_OFFSET
cla_body:
    .rept CLA_LOAD_SLOTS
    nop
    .endr
cla_arithmetic:
    nop
    addiu  $v0,$v0,1
    addiu  $t0,$t0,-1
    bnez   $t0,cla_body
     nop
cla_close:
    mfc0   $t4,$9
    nop
    nop
    mfc0   $t5,$9
    nop
    nop
    mfc0   $a1,$9
    nop
    nop
    .org cla_image + CLA_OPEN_OFFSET + CLA_TIMED_LINES*32
    sw     $t1,CLA_OPEN+0($t9)
    sw     $t2,CLA_OPEN+4($t9)
    sw     $t3,CLA_OPEN+8($t9)
    sw     $t4,CLA_CLOSE+0($t9)
    sw     $t5,CLA_CLOSE+4($t9)
    sw     $a1,CLA_CLOSE+8($t9)
    swc1   $f12,CLA_RESULT($t9)
    swc1   $f0,CLA_LOADS+0($t9)
    swc1   $f2,CLA_LOADS+4($t9)
    swc1   $f4,CLA_LOADS+8($t9)
    swc1   $f6,CLA_LOADS+12($t9)
    sw     $v0,CLA_LOOP($t9)
    cfc1   $t1,$31
    nop
    nop
    sw     $t1,CLA_FCSR($t9)
    bal    .Li_tags
     addiu $a2,$t9,CLA_I_AFTER
    bal    .Ld_tags
     addiu $a2,$t9,CLA_D_AFTER
    mtc0   $t6,$28
    mtc0   $t7,$29
    jr     $a3
     nop

.Li_tags:
    addiu  $t0,$t8,CLA_OPEN_OFFSET
    addiu  $a1,$t0,CLA_TIMED_LINES*32
3:  cache  0x04,0($t0)
    nop
    nop
    mfc0   $t1,$28
    sw     $t1,0($a2)
    addiu  $t0,$t0,32
    bne    $t0,$a1,3b
     addiu $a2,$a2,4
    jr     $ra
     nop

.Ld_tags:
    d_tag  0
    d_tag  16
    d_tag  32
    d_tag  48
    jr     $ra
     nop

    .org cla_image + CLA_CODE_BYTES
    .set pop
