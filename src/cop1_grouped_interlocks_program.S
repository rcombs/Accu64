#include "cop1_grouped_interlocks_layout.h"

    .set push
    .set noreorder
#ifdef GCI_CONVERSION_TRAIN
    .section .rodata.accu64.after_scopes.final.107.conversion_throughput,"a",@progbits
#elif defined GCI_CONVERSION_BOUNDARY
    .section .rodata.accu64.after_scopes.final.110.conversion_boundary,"a",@progbits
#else
    .section .rodata.accu64.after_scopes.final.105.grouped_interlocks,"a",@progbits
#endif
    .balign 32
    .globl gci_image, gci_open, gci_body, gci_close
gci_image:
    addiu  $sp,$sp,-64
    sd     $ra,0($sp)
    sd     $s0,8($sp)
    sd     $s1,16($sp)
    sd     $s2,24($sp)
    sd     $s3,32($sp)
    sd     $s4,40($sp)
    sd     $s5,48($sp)
    move   $s0,$a0
    move   $s1,$a1
    bal    1f
     nop
1:  addiu  $s2,$ra,gci_image-1b
    move   $t0,$s2
    addiu  $t1,$s2,GCI_CODE_BYTES
2:  cache  0x14,0($t0)
    addiu  $t0,$t0,32
    bne    $t0,$t1,2b
     nop
    sync

    /* Both the input and packed output start resident at their own tags. */
    move   $t0,$s0
    addiu  $t1,$t0,GCI_D_LINES*16
3:  lw     $t2,0($t0)
    addiu  $t0,$t0,16
    bne    $t0,$t1,3b
     nop
    mfc0   $s3,$28
    mfc0   $s4,$29
    bal    .Ld_tags
     addiu $a2,$s1,GCI_D_PRE
    bal    .Li_tags
     addiu $a2,$s1,GCI_I_PRE

#ifdef GCI_CONVERSION_TRAIN
    /* Consume all eight preloaded inputs only in the timed TRUNC slots. */
    .irp reg,0,1,2,3,4,5,6,7
    lwc1   $f\reg,4*\reg($a0)
    .endr
    .irp reg,8,9,10,11,12,13,14,15
    mtc1   $zero,$f\reg
    .endr
#elif defined GCI_CONVERSION_BOUNDARY
    /* All subtraction variants enter the timing window with identical
       values in the scaled FPRs and the integer consumer registers. */
    lwc1   $f8,0($a0)
    lwc1   $f9,4($a0)
    lwc1   $f10,8($a0)
    lwc1   $f11,12($a0)
#else
    lui    $t0,0x4780            /* 65536.0 */
    mtc1   $t0,$f16
    lui    $t0,0x3fa0            /* 1.25, the isolated multiplier's left operand */
    mtc1   $t0,$f2
    lui    $t0,0x47a0            /* 81920.0, identical to the multiply result */
    mtc1   $t0,$f12
    lui    $t0,1
    ori    $t0,$t0,0x4000        /* 81920 as a signed word */
    mtc1   $t0,$f18
    mtc1   $zero,$f8
#endif
    ctc1   $zero,$31
#ifdef GCI_CONVERSION_BOUNDARY
    lw     $t0,CBS_INTEGER_SEED+0($s1)
    lw     $t1,CBS_INTEGER_SEED+4($s1)
    lw     $t2,CBS_INTEGER_SEED+8($s1)
    lw     $t3,CBS_INTEGER_SEED+12($s1)
#else
    move   $t0,$zero
#endif
    lui    $t7,0xffff
    addiu  $a3,$a0,GCI_OUTPUT_OFFSET
    addiu  $t6,$zero,GCI_ROWS_PER_LOOP
    sync
    b      gci_open
     nop

    .org gci_image + GCI_BODY_OFFSET - 40
gci_open:
    mfc0   $s5,$9
    nop
    nop
    mfc0   $v0,$9
    nop
    nop
    mfc0   $t8,$9
    nop
    nop
    nop
gci_body:
    .rept GCI_BODY_WORDS
    nop
    .endr
gci_close:
    sync
    mfc0   $t4,$9
    nop
    nop
    mfc0   $t5,$9
    nop
    nop
    mfc0   $v1,$9
    nop
    nop
    sw     $s5,GCI_OPEN+0($s1)
    sw     $v0,GCI_OPEN+4($s1)
    sw     $t8,GCI_OPEN+8($s1)
    sw     $t4,GCI_CLOSE+0($s1)
    sw     $t5,GCI_CLOSE+4($s1)
    sw     $v1,GCI_CLOSE+8($s1)
#ifdef GCI_CONVERSION_BOUNDARY
    .globl cbs_value_store
cbs_value_store:
#endif
    sw     $t0,GCI_VALUE($s1)
    swc1   $f0,GCI_CONVERTED($s1)
    swc1   $f8,GCI_PRODUCT($s1)
    sw     $a0,GCI_END_INPUT($s1)
    sw     $a3,GCI_END_OUTPUT($s1)
#ifdef GCI_CONVERSION_TRAIN
    .irp reg,8,9,10,11,12,13,14,15
    swc1   $f\reg,4*(\reg-8)($a3)
    .endr
#elif defined GCI_CONVERSION_BOUNDARY
    swc1   $f0,CBS_CONVERTED+0($s1)
    swc1   $f1,CBS_CONVERTED+4($s1)
    swc1   $f2,CBS_CONVERTED+8($s1)
    swc1   $f3,CBS_CONVERTED+12($s1)
#endif
    cfc1   $t0,$31
    nop
    nop
    sw     $t0,GCI_FCSR($s1)
    bal    .Li_tags
     addiu $a2,$s1,GCI_I_POST
    bal    .Ld_tags
     addiu $a2,$s1,GCI_D_POST
    mtc0   $s3,$28
    mtc0   $s4,$29
    ld     $ra,0($sp)
    ld     $s0,8($sp)
    ld     $s1,16($sp)
    ld     $s2,24($sp)
    ld     $s3,32($sp)
    ld     $s4,40($sp)
    ld     $s5,48($sp)
    jr     $ra
     addiu $sp,$sp,64

.Li_tags:
    addiu  $t0,$s2,GCI_I_BASE
    addiu  $t1,$t0,GCI_I_LINES*32
4:  cache  0x04,0($t0)
    nop
    nop
    mfc0   $t2,$28
    sw     $t2,0($a2)
    addiu  $t0,$t0,32
    bne    $t0,$t1,4b
     addiu $a2,$a2,4
    jr     $ra
     nop
.Ld_tags:
    move   $t0,$s0
    addiu  $t1,$t0,GCI_D_LINES*16
5:  cache  0x05,0($t0)
    nop
    nop
    mfc0   $t2,$28
    sw     $t2,0($a2)
    addiu  $t0,$t0,16
    bne    $t0,$t1,5b
     addiu $a2,$a2,4
    jr     $ra
     nop
    .org gci_image + GCI_CODE_BYTES
    .set pop
