#include "rdram_fixtures.h"

    .set noreorder
    .set noat
    .section .text.semantic_cpu_enter,"ax",@progbits
    .globl semantic_cpu_enter,semantic_cpu_recovery
    .ent semantic_cpu_enter
semantic_cpu_enter:
    addiu $sp,$sp,-32
    sd $ra,0($sp)
    sd $s0,8($sp)
    sd $s1,16($sp)
    move $s0,$a0
    mfc0 $s1,$12
    lw $t0,84($s0)
    lui $t1,0x2000
    or $t0,$t0,$t1
    addiu $t1,$zero,-32
    and $t0,$t0,$t1
    mtc0 $t0,$12
    .rept 8
    nop
    .endr
    ld $t0,48($s0)
    ld $t1,56($s0)
    ld $t2,64($s0)
    ld $t3,72($s0)
    dmtc1 $t0,$f0
    dmtc1 $t1,$f2
    dmtc1 $t2,$f4
    dmtc1 $t3,$f6
    lw $t0,80($s0)
    ctc1 $t0,$31
    ld $t0,32($s0)
    ld $t1,40($s0)
    mthi $t0
    mtlo $t1
    ld $t0,0($s0)
    ld $t1,8($s0)
    ld $t2,16($s0)
    ld $t3,24($s0)
    la $t7,semantic_cpu_recovery
    /* Switch privilege only with ERET, after all kernel memory accesses.
       No instruction fetch from KSEG0 occurs in the guest privilege mode. */
    lw $t4,84($s0)
    ori $t4,$t4,2
    mtc0 $a1,$14
    mtc0 $t4,$12
    .rept 8
    nop
    .endr
    eret
    nop
semantic_cpu_recovery:
    /* A normal guest can return with CU1 disabled. Capture its Status and
       enable COP1 before reading FPRs, preserving its FR setting. */
    mfc0 $k1,$12
    lui $k0,0x2000
    or $k0,$k0,$k1
    addiu $t4,$zero,-32
    and $k0,$k0,$t4
    mtc0 $k0,$12
    .rept 8
    nop
    .endr
    sw $k1,84($s0)
    sd $t0,0($s0)
    sd $t1,8($s0)
    sd $t2,16($s0)
    sd $t3,24($s0)
    mfhi $t0
    mflo $t1
    sd $t0,32($s0)
    sd $t1,40($s0)
    dmfc1 $t0,$f0
    dmfc1 $t1,$f2
    dmfc1 $t2,$f4
    dmfc1 $t3,$f6
    sd $t0,48($s0)
    sd $t1,56($s0)
    sd $t2,64($s0)
    sd $t3,72($s0)
    cfc1 $t0,$31
    sw $t0,80($s0)
    ori $t0,$zero,1
    sw $t0,88($s0)
    ctc1 $zero,$31
    mtc0 $s1,$12
    .rept 8
    nop
    .endr
    ld $ra,0($sp)
    ld $s0,8($sp)
    ld $s1,16($sp)
    jr $ra
     addiu $sp,$sp,32
    .end semantic_cpu_enter

    .section .text.semantic_exception_vector,"ax",@progbits
    .globl semantic_exception_vector
    .ent semantic_exception_vector
semantic_exception_vector:
    lui $k0,0xa01a
    ori $k0,$k0,0x3000
    sw $k1,52($k0)
    ori $k1,$zero,1
    sw $k1,0($k0)
    mfc0 $k1,$13
    sw $k1,4($k0)
    mfc0 $k1,$14
    sw $k1,8($k0)
    mfc0 $k1,$12
    sw $k1,12($k0)
    dmfc0 $k1,$8
    sd $k1,16($k0)
    dmfc0 $k1,$4
    sd $k1,24($k0)
    dmfc0 $k1,$20
    sd $k1,32($k0)
    dmfc0 $k1,$10
    sd $k1,40($k0)
    /* The fault may itself be COP1-unusable. Save the original Status
       above, then enable CU1 in kernel mode before inspecting FCSR. */
    lw $k1,60($k0)
    ori $k1,$k1,2
    mtc0 $k1,$12
    .rept 8
    nop
    .endr
    cfc1 $k1,$31
    sw $k1,48($k0)
    ctc1 $zero,$31
    lw $k1,60($k0)
    ori $k1,$k1,2
    mtc0 $k1,$12
    lw $k1,56($k0)
    mtc0 $k1,$14
    .rept 8
    nop
    .endr
    eret
    nop
    .end semantic_exception_vector
