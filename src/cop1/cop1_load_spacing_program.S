#include "cop1_load_spacing_layout.h"

    .set push
    .set noreorder
    .set nomacro
    .section .rodata.accu64.after_scopes.final.99.cop1_load_spacing,"a",@progbits

    .macro tag address,value
    cache  0x05,0(\address)
    nop
    nop
    mfc0   \value,$28
    .endm

    .balign 32
    .globl cls_runner, cls_slots, cls_open, cls_close
cls_runner:
    sd     $ra,CLS_SAVE+48($a3)
    sd     $s0,CLS_SAVE+0($a3)
    sd     $s1,CLS_SAVE+8($a3)
    sd     $s2,CLS_SAVE+16($a3)
    sd     $s3,CLS_SAVE+24($a3)
    sd     $s4,CLS_SAVE+32($a3)
    sd     $s5,CLS_SAVE+40($a3)
    bal    1f
     nop
1:  addiu  $t0,$ra,cls_runner-1b
    addiu  $t1,$t0,CLS_CODE_BYTES
2:  cache  0x14,0($t0)
    addiu  $t0,$t0,32
    bne    $t0,$t1,2b
     nop
    sync

    /* The four address registers and all issue PCs are common to all arms. */
    or     $t0,$a0,$zero
    addu   $t1,$t0,$a1
    addu   $t2,$t1,$a1
    addu   $t3,$t2,$a1
    lw     $a0,0($t0)
    lw     $a0,0($t1)
    lw     $a0,0($t2)
    lw     $a0,0($t3)
    andi   $t7,$a2,CLS_COLD_BIT
    beqz   $t7,3f
     andi  $t4,$a2,0xff
    cache  0x11,0($t0)
3:  sync
    mfc0   $s4,$28
    mfc0   $s5,$29
    tag    $t0,$s0
    tag    $t1,$s1
    tag    $t2,$s2
    tag    $t3,$s3

    lui    $v0,0x1234
    or     $v1,$v0,$zero
    or     $a1,$v0,$zero
    or     $a2,$v0,$zero
    mtc1   $v0,$f0
    mtc1   $v0,$f2
    mtc1   $v0,$f4
    mtc1   $v0,$f6
    lui    $a0,0x40a0
    mtc1   $a0,$f8

    .org cls_runner + CLS_BODY_OFFSET - 12
cls_open:
    mfc0   $t5,$9
    nop
    nop
cls_slots:
    .rept CLS_SLOTS
    nop
    .endr
    addiu  $t4,$t4,-1
    bnez   $t4,cls_slots
     nop
cls_close:
    mfc0   $t6,$9
    nop
    nop
    sync
    mfc0   $t7,$9
    nop
    nop

    sw     $t5,CLS_OPEN($a3)
    sw     $t6,CLS_CLOSE($a3)
    sw     $t7,CLS_ORDERED($a3)
    sw     $v0,CLS_GP+0($a3)
    sw     $v1,CLS_GP+4($a3)
    sw     $a1,CLS_GP+8($a3)
    sw     $a2,CLS_GP+12($a3)
    swc1   $f0,CLS_FP+0($a3)
    swc1   $f2,CLS_FP+4($a3)
    swc1   $f4,CLS_FP+8($a3)
    swc1   $f6,CLS_FP+12($a3)
    sw     $s0,CLS_PRE+0($a3)
    sw     $s1,CLS_PRE+4($a3)
    sw     $s2,CLS_PRE+8($a3)
    sw     $s3,CLS_PRE+12($a3)
    tag    $t0,$s0
    tag    $t1,$s1
    tag    $t2,$s2
    tag    $t3,$s3
    sw     $s0,CLS_POST+0($a3)
    sw     $s1,CLS_POST+4($a3)
    sw     $s2,CLS_POST+8($a3)
    sw     $s3,CLS_POST+12($a3)
    mtc0   $s4,$28
    mtc0   $s5,$29
    ld     $s0,CLS_SAVE+0($a3)
    ld     $s1,CLS_SAVE+8($a3)
    ld     $s2,CLS_SAVE+16($a3)
    ld     $s3,CLS_SAVE+24($a3)
    ld     $s4,CLS_SAVE+32($a3)
    ld     $s5,CLS_SAVE+40($a3)
    ld     $ra,CLS_SAVE+48($a3)
    jr     $ra
     nop

    .org cls_runner + CLS_CODE_BYTES
    .set pop
