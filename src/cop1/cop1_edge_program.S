/* The first value in each cache line is the test lane. Keep the other two
 * dependency gaps at six instructions and move only the selected gap's
 * NOPs from a reserve after MFC1. All loop bodies have the same length. */
    .set noreorder
#include "cop1_pack_words.inc"
    .section .text.accu_cop1_edges,"ax",@progbits

    .macro gap count
    .rept \count
    nop
    .endr
    .endm

    .macro edge name, kind, distance
    .balign 32
    .global \name
    .ent \name
\name:
    move      $t9,$ra
    move      $v0,$a1
    li        $t1,4
    bne       $a1,$t1,2f
     nop
    li        $a1,2             /* Input-only miss starts with clean aliases. */
2:  jal       accu_cop1_prepare_access
     nop
    bne       $v0,$t1,4f
     addiu    $a1,$a0,1024
    move      $t0,$a1
    li        $t6,64
3:  lw        $t4,0($t0)        /* Replace only the output aliases with hot tags. */
    addiu     $t6,$t6,-1
    bnez      $t6,3b
     addiu    $t0,$t0,16
    sync
4:  ctc1      $zero,$31
    mtc1      $a3,$f16          /* Test lane scale. */
    lui       $t0,0x4780
    mtc1      $t0,$f14          /* Fixed 65536.0 for the other lanes. */
    lui       $t0,0x3fa0
    mtc1      $t0,$f18          /* Independent 1.25 for the TRUNC case. */
    move      $a3,$a1
    lui       $t7,0xffff
    li        $t6,64
    /* Preparation runs at a different I-cache tag. Warm the timed
       lines after it returns so a shared index cannot evict them. */
    la        $t0,.Lstart\@
    la        $t1,.Lreturn\@
6:  cache     0x14,0($t0)
    addiu     $t0,$t0,32
    sltu      $t2,$t1,$t0
    beqz      $t2,6b
     nop
    b         .Lstart\@
     nop
    .balign 32
.Lstart\@:
    mfc0      $v0,$9
    gap       2
    mfc0      $a1,$9
    gap       4
    mfc0      $t8,$9
    gap       3
5:  lwc1      $f0,0($a0)
    .if \kind == 0
    gap       \distance
    .else
    gap       6
    .endif
    .if \kind == 2
    mul.s     $f8,$f18,$f16
    .else
    mul.s     $f8,$f0,$f16
    .endif
    .if \kind == 1
    gap       \distance
    .else
    gap       6
    .endif
    .if \kind == 2
    trunc.w.s $f0,$f0           /* Convert the loaded zero or ordinary finite value. */
    .else
    trunc.w.s $f0,$f8
    .endif
    .if \kind == 2
    gap       \distance
    .else
    gap       6
    .endif
    mfc1      $t0,$f0
    gap       (12-\distance)

    /* Common guard-lane sequence at the same
       instruction slots for every arm. Use only even FPRs for FR=0.
       Lane three reuses its input register for its product. */
    lwc1      $f2,4($a0)
    lwc1      $f4,8($a0)
    lwc1      $f6,12($a0)
    mul.s     $f10,$f2,$f14
    mul.s     $f12,$f4,$f14
    mul.s     $f6,$f6,$f14
    trunc.w.s $f2,$f10
    trunc.w.s $f4,$f12
    trunc.w.s $f6,$f6
    mfc1      $t1,$f2
    mfc1      $t2,$f4
    mfc1      $t3,$f6
    pack_fixed_words
    addiu     $a0,$a0,16
    addiu     $t6,$t6,-1
    bnez      $t6,5b
     addiu    $a3,$a3,16
    sync
    mfc0      $t4,$9
    gap       2
    mfc0      $v1,$9
    gap       2
    mfc0      $t2,$9
    gap       2
    sw        $v0,8($a2)
    sw        $a1,12($a2)
    sw        $t8,16($a2)
    sw        $t4,20($a2)
    sw        $v1,24($a2)
    sw        $t2,28($a2)
    cfc1      $v1,$31
    mfc1      $t0,$f8
    nop
    sw        $v1,0($a2)
    sw        $t0,4($a2)
.Lreturn\@:
    jr        $t9
     subu     $v0,$t4,$t8
    .end \name
    .endm

    edge accu_edge_load_0,0,0
    edge accu_edge_load_1,0,1
    edge accu_edge_load_6,0,6
    edge accu_edge_mul_0,1,0
    edge accu_edge_mul_1,1,1
    edge accu_edge_mul_6,1,6
    edge accu_edge_trunc_0,2,0
    edge accu_edge_trunc_1,2,1
    edge accu_edge_trunc_6,2,6

/* Save and reload the full-width even registers with FR=1. */
    .macro edge_fprs op
    \op $f0,0($a0)
    \op $f2,8($a0)
    \op $f4,16($a0)
    \op $f6,24($a0)
    \op $f8,32($a0)
    \op $f10,40($a0)
    \op $f12,48($a0)
    \op $f14,56($a0)
    \op $f16,64($a0)
    \op $f18,72($a0)
    jr $ra
     nop
    .endm

    .globl accu_edge_fpr_save
accu_edge_fpr_save:
    edge_fprs sdc1

    .globl accu_edge_fpr_restore
accu_edge_fpr_restore:
    edge_fprs ldc1
