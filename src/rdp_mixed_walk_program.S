#include "rdp_mixed_walk_layout.h"
#include "rdp_sustained_rsp_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.rdp_mixed_walk_image,"a",@progbits
    .balign 32
    .globl accu_mw_code, accu_mw_code_end, accu_mw_lw, accu_mw_call, accu_mw_target
accu_mw_code:
    addiu   $sp,$sp,-96
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    sd      $fp,72($sp)
    sd      $gp,80($sp)
    bal     1f
     move   $s0,$a0
1:  addiu   $t0,$ra,.Lhot-1b
    addiu   $t1,$ra,.Lhot_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop

    .macro gate count
1:  mfc0    $t0,$9
    subu    $t1,$t0,\count
    bltz    $t1,1b
     nop
    .endm

    /* VR4300 §5.4.8 and §11.2. Read index tags outside the timed body. */
    .macro tag op, address, offset
    cache   \op,0(\address)
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,\offset($a0)
    .endm

    .macro snapshot offset
    addiu   $a0,$s0,\offset
    lui     $t9,0xa410
    mfc0    $t0,$9
    lw      $t1,8($t9)
    mfc0    $t2,$9
    sw      $t0,MW_CUT_LO($a0)
    sw      $t1,MW_CUT_CURRENT($a0)
    sw      $t2,MW_CUT_HI($a0)
    lw      $t0,0($t9)
    lw      $t1,4($t9)
    lw      $t2,12($t9)
    sw      $t0,MW_CUT_START($a0)
    sw      $t1,MW_CUT_END($a0)
    sw      $t2,MW_CUT_STATUS($a0)
    lui     $t9,0xa430
    lui     $t8,0xa440
    lui     $t7,0xa404
    lw      $t0,8($t9)
    lw      $t1,16($t8)
    lw      $t2,16($t7)
    sw      $t0,MW_CUT_MI($a0)
    sw      $t1,MW_CUT_BEAM($a0)
    sw      $t2,MW_CUT_SP($a0)
    lw      $t0,4($t7)
    lw      $t1,8($t7)
    mfc0    $t2,$9
    sw      $t0,MW_CUT_DRAM($a0)
    sw      $t1,MW_CUT_RD($a0)
    sw      $t2,MW_CUT_CLOSE($a0)
    .endm

    .balign 32
.Lhot:
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,MW_TAG_LO($s0)
    sw      $t1,MW_TAG_HI($s0)
    lw      $s4,MW_I_SEED($s0)
    lw      $s5,MW_D_SEED($s0)
    lw      $s6,MW_MIXED($s0)
    li      $gp,0xa55aa55a
    move    $s7,$zero
    addiu   $a0,$s0,MW_TAGS
.Lprime:
    cache   0x14,0($s4)
    lw      $t1,0($s5)
    andi    $t0,$s7,1
    and     $t0,$t0,$s6
    beqz    $t0,1f
     addiu  $s7,$s7,1
    sw      $gp,4($s5)
1:  tag     0x04,$s4,0
    tag     0x05,$s5,4
    addiu   $s4,$s4,32
    addiu   $s5,$s5,16
    sltiu   $t0,$s7,MW_STEPS
    bnez    $t0,.Lprime
     addiu  $a0,$a0,MW_TAG_SIZE

    lui     $t8,0xa440
    mfc0    $a2,$9
    lw      $t2,16($t8)
    move    $t9,$a2
    li      $gp,MW_EDGE_LIMIT
.Lline:
    mfc0    $t0,$9
    lw      $t3,16($t8)
    mfc0    $t1,$9
    andi    $t4,$t2,0x3fe
    xori    $t4,$t4,MW_LINE-2
    andi    $t5,$t3,0x3fe
    xori    $t5,$t5,MW_LINE
    or      $t4,$t4,$t5
    beqz    $t4,.Lbeam
     subu   $t4,$t1,$a2
    sltu    $t4,$t4,$gp
    beqz    $t4,.Lreturn
     move   $t2,$t3
    b       .Lline
     move   $t9,$t0
.Lbeam:
    sw      $t2,MW_EDGE($s0)
    sw      $t3,MW_EDGE+4($s0)
    sw      $t9,MW_EDGE+8($s0)
    sw      $t1,MW_EDGE+12($s0)
    move    $s1,$t1
    lw      $t9,MW_OFFER_PORT($s0)
    lw      $t2,MW_OFFER_WORD($s0)
    addiu   $a1,$s1,MW_END_AGE
    gate    $a1
    mfc0    $t0,$9
    sw      $t2,0($t9)
    sync
    mfc0    $t1,$9
    sw      $t0,MW_END_BRACKET($s0)
    sw      $t1,MW_END_BRACKET+4($s0)

    lui     $t9,0xa404
    addiu   $a1,$s1,MW_RELEASE_AGE
    lw      $t2,MW_RELEASE_WORD($s0)  /* Zero is the SP_STATUS sham. */
    gate    $a1
    mfc0    $t0,$9
    sw      $t2,16($t9)
    sync
    mfc0    $t1,$9
    sw      $t0,MW_RELEASE_BRACKET($s0)
    sw      $t1,MW_RELEASE_BRACKET+4($s0)

    addiu   $a1,$s1,MW_CPU_AGE-256
    gate    $a1
    snapshot MW_BEFORE
    lw      $s4,MW_I($s0)
    lw      $s5,MW_D($s0)
    lw      $a1,MW_AGE($s0)
    addu    $a1,$s1,$a1
    move    $s2,$zero
    move    $s3,$zero
    move    $s7,$zero
    move    $v0,$zero
    move    $fp,$zero
    addiu   $s6,$zero,MW_STEPS
    gate    $a1
    /* VR4300 §6.3.3. Each timestamp is in CP0 Count, half CPU rate.
       The first four accesses retain the low halves in registers. */
    mfc0    $s1,$9
.Lwork:
    mfc0    $t1,$9
accu_mw_lw:
    lw      $t0,0($s5)
    addu    $fp,$fp,$t0
    mfc0    $t2,$9
    andi    $t0,$s6,3
    beqz    $t0,.Lcall
     nop
    nop
    nop
    nop
    nop
    andi    $t0,$s6,1
    beqz    $t0,.Lcall
     nop
    nop
    nop
    nop
    nop
.Lcall:
accu_mw_call:
    jalr    $s4
     nop
    mfc0    $t3,$9
    sltiu   $t0,$v0,MW_TRACE+1
    beqz    $t0,.Lnext
     nop
    andi    $t1,$t1,0xffff
    andi    $t2,$t2,0xffff
    andi    $t3,$t3,0xffff
    dsll    $s2,$s2,16
    or      $s2,$s2,$t1
    dsll    $s3,$s3,16
    or      $s3,$s3,$t2
    dsll    $s7,$s7,16
    or      $s7,$s7,$t3
.Lnext:
    addiu   $s4,$s4,32
    addiu   $s6,$s6,-1
    bnez    $s6,.Lwork
     addiu  $s5,$s5,16
    mfc0    $gp,$9
    snapshot MW_AFTER
    sw      $s1,MW_OPEN($s0)
    sw      $gp,MW_CLOSE($s0)
    sw      $fp,MW_SUM($s0)
    sw      $v0,MW_COUNT($s0)
    sd      $s2,MW_PACKED($s0)
    sd      $s3,MW_PACKED+8($s0)
    sd      $s7,MW_PACKED+16($s0)
    lw      $s4,MW_I($s0)
    lw      $s5,MW_D($s0)
    addiu   $s7,$zero,MW_STEPS
    addiu   $a0,$s0,MW_TAGS
.Lcheck:
    tag     0x04,$s4,8
    tag     0x05,$s5,12
    addiu   $s4,$s4,32
    addiu   $s5,$s5,16
    addiu   $s7,$s7,-1
    bnez    $s7,.Lcheck
     addiu  $a0,$a0,MW_TAG_SIZE
.Lreturn:
    lw      $t0,MW_TAG_LO($s0)
    lw      $t1,MW_TAG_HI($s0)
    mtc0    $t0,$28
    mtc0    $t1,$29
    nop
    nop
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    ld      $fp,72($sp)
    ld      $gp,80($sp)
    jr      $ra
     addiu  $sp,$sp,96
    .balign 32
.Lhot_end:
accu_mw_code_end:
accu_mw_target:
    addiu   $v0,$v0,1
    jr      $ra
     nop
    .space  32-(.-accu_mw_target)

#define SCA_WORKER_ENTRY accu_mw_rsp
#define SCA_WORKER_BREAK accu_mw_rsp_break
#define SCA_WORKER_END accu_mw_rsp_end
#define SCA_WORKER_GROUPS MW_GROUPS
#include "rdp_sustained_rsp_worker.inc"
    .set pop
