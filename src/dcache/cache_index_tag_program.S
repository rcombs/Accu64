#include "cache_index_tag_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"
#include "rdram_fixtures.h"

    .set push
    .set noreorder
    .section .rodata.cache_index_tag,"a",@progbits
    .balign 32
    .globl cst_body,cst_wrapper,cst_operations
cst_body:
    mfc0   $t0,$9
    .org cst_body + CST_OPCODE
1:  or     $t2,$a0,$zero       /* Same index operand and PC as CACHE. */
    bne    $a0,$a1,1b
     addu  $a0,$a0,$a2
    mfc0   $t1,$9
    nop
    nop
    nop
    sw     $t0,CST_OPEN($a3)
    sw     $t1,CST_CLOSE($a3)
    jr     $ra
     sw    $a0,CST_CURSOR($a3)
    .org cst_body + CST_CODE_BYTES

    /* Called from the uncached RDRAM alias. Nothing can displace the
       two warmed lines between this fill and the cached entry. */
    .balign 32
cst_wrapper:
    move   $a3,$a0
    lw     $t9,CST_ENTRY($a3)
    lw     $a0,CST_FIRST($a3)
    lw     $a1,CST_LAST($a3)
    lw     $a2,CST_STEP($a3)
    srl    $t0,$t9,29
    andi   $t0,$t0,1
    bnez   $t0,2f
     nop
    cache  0x14,0($t9)
    cache  0x14,32($t9)
2:  jr     $t9
     nop
    .org cst_wrapper + CST_WRAPPER_BYTES

cst_operations:
    or     $t2,$a0,$zero
    cache  0x08,0($a0)
    cache  0x00,0($a0)
    or     $t2,$a0,$zero
    cache  0x09,0($a0)
    cache  0x01,0($a0)

    .section .rodata.accu64.after_scopes.cache_index_train,"a",@progbits
    .balign 32
    .globl cst_train_body,cst_train_wrapper,cst_train_offers,cst_train_ops

    .macro cst_count3 a,b,c,extra=0
    mfc0   \a,$9
    nop
    nop
    mfc0   \b,$9
    .if \extra
    nop
    nop
    .endif
    nop
    nop
    mfc0   \c,$9
    .endm

    /* Halted SP DMEM. The same four PCs are used for both tag stores and
       both shams. BCD1 Stage 2 has this increment, taken branch and NOP.
       VR4300 §5.4.8 and ch. 16 specify the tags written, but no timing
       for this instruction train under uncached fetch or PI traffic. */
cst_train_body:
    cst_count3 $t3,$t4,$t5
    .org cst_train_body + CST_TRAIN_OPCODES
1:  or     $zero,$a0,$zero
    or     $zero,$a0,$zero
    or     $zero,$a0,$zero
    or     $zero,$a0,$zero
    addu   $a0,$a0,$a2
    bne    $a0,$a1,1b
     nop
    cst_count3 $t6,$t7,$t8
    jr     $ra
     nop
    .org cst_train_body + CST_TRAIN_BODY_BYTES

    .set CST_TRAIN_CODE, ACCU_SCRATCH_BASE + CST_TRAIN_CODE_OFFSET
    .balign 32
cst_train_wrapper:
    /* Uncached entry. Save the calling state and load the complete plan
       before warming the fixed RDRAM lines. Through the close there are
       only cached instruction fetches, DMEM fetches, and explicit MMIO. */
    addiu  $sp,$sp,-80
    sd     $ra,64($sp)
    sd     $s0,0($sp)
    sd     $s1,8($sp)
    sd     $s2,16($sp)
    sd     $s3,24($sp)
    sd     $s4,32($sp)
    sd     $s5,40($sp)
    sd     $s6,48($sp)
    sd     $s7,56($sp)
    move   $s0,$a0
    lw     $s1,CST_TRAIN_ORIGIN($s0)
    lw     $a3,CST_TRAIN_PHASE($s0)
    lw     $a0,CST_TRAIN_FIRST($s0)
    lw     $a1,CST_TRAIN_END($s0)
    lw     $a2,CST_TRAIN_STEP($s0)
    li     $t9,CST_TRAIN_CODE + CST_TRAIN_ENTRY
    move   $t4,$t9
    li     $t5,CST_TRAIN_CODE + CST_TRAIN_CODE_BYTES
2:  cache  0x14,0($t4)
    addiu  $t4,$t4,32
    bne    $t4,$t5,2b
     nop
    jr     $t9
     nop

    .org cst_train_wrapper + CST_TRAIN_ENTRY
    sru_refresh_poll
    move   $s2,$v0
    move   $s3,$t7
    move   $s4,$v1
    /* Let the BANK boundary settle. Recheck the covered age in C after
       return. No RI reads are issued once the phase gate starts. */
    ori    $t0,$zero,192
3:  mfc0   $t1,$9
    subu   $t1,$t1,$s3
    sltu   $t1,$t1,$t0
    bnez   $t1,3b
     nop
    lui    $v0,0xa460
    li     $t0,CST_TRAIN_DEST
    li     $t1,CST_TRAIN_CART
    ori    $t2,$zero,CST_TRAIN_PI_BYTES - 1
    li     $t9,CST_TRAIN_CODE
    addiu  $t9,$t9,.Ltrain_runway-cst_train_wrapper+20
    accu_count_phase_jump $s1
.Ltrain_runway:
    .rept 5
    nop
    .endr
    b      .Ltrain_setup
     nop
.Ltrain_setup:
    cst_count3 $s5,$s6,$s7,1
cst_train_offers:
    nop
    nop
    nop
    sync
    li     $t9,CST_DMEM
    cst_count3 $t0,$t1,$t2
    jalr   $t9
     nop

    /* The cached return tap identifies the actual half and RCP residue.
       This is the first PI_STATUS read since the offer. */
    cst_count3 $v1,$a1,$a2
    lw     $t9,16($v0)
    sw     $s2,CST_TRAIN_EDGE($s0)
    sw     $s3,CST_TRAIN_EDGE+4($s0)
    sw     $s4,CST_TRAIN_EDGE_FOUND($s0)
    sw     $s5,CST_TRAIN_SETUP($s0)
    sw     $s6,CST_TRAIN_SETUP+4($s0)
    sw     $s7,CST_TRAIN_SETUP+8($s0)
    sw     $t0,CST_TRAIN_LAUNCH($s0)
    sw     $t1,CST_TRAIN_LAUNCH+4($s0)
    sw     $t2,CST_TRAIN_LAUNCH+8($s0)
    sw     $t3,CST_TRAIN_OPEN($s0)
    sw     $t4,CST_TRAIN_OPEN+4($s0)
    sw     $t5,CST_TRAIN_OPEN+8($s0)
    sw     $t6,CST_TRAIN_CLOSE($s0)
    sw     $t7,CST_TRAIN_CLOSE+4($s0)
    sw     $t8,CST_TRAIN_CLOSE+8($s0)
    sw     $v1,CST_TRAIN_RETURN($s0)
    sw     $a1,CST_TRAIN_RETURN+4($s0)
    sw     $a2,CST_TRAIN_RETURN+8($s0)
    sw     $t9,CST_TRAIN_STATUS($s0)
    sw     $a0,CST_TRAIN_CURSOR($s0)
    ld     $ra,64($sp)
    ld     $s0,0($sp)
    ld     $s1,8($sp)
    ld     $s2,16($sp)
    ld     $s3,24($sp)
    ld     $s4,32($sp)
    ld     $s5,40($sp)
    ld     $s6,48($sp)
    ld     $s7,56($sp)
    jr     $ra
     addiu $sp,$sp,80
    .org cst_train_wrapper + CST_TRAIN_CODE_BYTES

    .globl cst_train_pi_stores
cst_train_pi_stores:
    sw     $t0,0($v0)
    sw     $t1,4($v0)
    sw     $t2,12($v0)
cst_train_ops:
    cache  0x08,0($a0)
    cache  0x08,32($a0)
    cache  0x08,64($a0)
    cache  0x08,96($a0)
    cache  0x09,0($a0)
    cache  0x09,16($a0)
    cache  0x09,32($a0)
    cache  0x09,48($a0)
    .set pop
