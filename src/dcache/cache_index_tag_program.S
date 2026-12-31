#include "cache_index_tag_layout.h"
#include "cache_index_recovery_layout.h"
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

    .set push
    .set noreorder
    .section .rodata.accu64.after_scopes.final.999.zz_cache_index_recovery,"a",@progbits
    .balign 32
    .globl cir_body,cir_runner,cir_store,cir_mixed,cir_train_ops

cir_body:
    /* The patched slot at 0x1c ends line 0. Slot 0x20 starts line 1,
       which can be invalidated independently of the surrounding lines. */
    .org cir_body + 0x14
    mfc0   $t0,$9
    .org cir_body + CIR_STORE_PC
    or     $zero,$a1,$a2
    .org cir_body + CIR_LAST_PC
    .rept CIR_TRAIN_SLOTS
    or     $zero,$a0,$zero
    .endr
    .org cir_body + 0x38
    mfc0   $t1,$9
    nop
    nop
    jr     $ra
     ori   $v0,$zero,CIR_MARKER
    .org cir_body + CIR_BODY_BYTES

cir_store:
    sw     $a2,0($a1)
cir_mixed:
    cache  0x09,CST_D_INDEX-CST_I_INDEX($a0)
    cache  0x08,CST_I_INDEX-CST_D_INDEX($a0)
cir_train_ops:
    .set cir_tag_offset,0
    .rept CIR_TRAIN_SLOTS
    cache  0x09,cir_tag_offset($a0)
    .set cir_tag_offset,cir_tag_offset+16
    .endr

    .balign 32
    .set CIR_RUN,ACCU_SCRATCH_BASE+CIR_RUN_OFFSET
cir_runner:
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
    lw     $s1,CIR_ORIGIN($s0)
    lw     $a3,CIR_PHASE($s0)
    lw     $s7,CIR_ENTRY($s0)
    lw     $a0,CIR_INDEX($s0)
    lw     $s4,CIR_COLD($s0)
    /* a1/a2 already carry the selected sink and store word. */
    li     $t9,CIR_RUN+CIR_RUN_ENTRY
    move   $t4,$t9
    li     $t5,CIR_RUN+CIR_RUN_BYTES
1:  cache  0x14,0($t4)
    addiu  $t4,$t4,32
    bne    $t4,$t5,1b
     nop
    jr     $t9
     nop

    .org cir_runner + CIR_RUN_ENTRY
    move   $s5,$zero
    move   $s6,$zero
    srl    $t0,$s7,29
    andi   $t0,$t0,1
    bnez   $t0,3f
     nop
    cache  0x14,0($s7)
    cache  0x14,32($s7)
    cache  0x14,64($s7)
    beqz   $s4,2f
     nop
    cache  0x00,32($s7)
2:  cache  0x04,0($s7)
    nop
    nop
    mfc0   $s5,$28
    nop
    nop
    cache  0x04,32($s7)
    nop
    nop
    mfc0   $s6,$28
    nop
    nop
    cache  0x04,64($s7)
    nop
    nop
    mfc0   $t0,$28
    nop
    nop
    sw     $t0,CIR_PRE_CODE+8($s0)

3:  srl    $t0,$a1,29
    xori   $t0,$t0,4
    bnez   $t0,.Lcir_tag
     nop
    /* The cached sink has a separate D index. Warm it and record the
       actual tag before setting up the timed Index Store Tag. */
    lw     $t0,0($a1)
    cache  0x05,0($a1)
    nop
    nop
    mfc0   $t0,$28
    nop
    nop
    sw     $t0,CIR_SINK_PRE($s0)
.Lcir_tag:
    lui    $t0,2
    ori    $t0,$t0,0x7000
    mtc0   $t0,$28
    mtc0   $zero,$29
    nop
    nop
    move   $t8,$s4
    sru_refresh_poll
    move   $s2,$v0
    move   $s3,$t7
    move   $s4,$v1
    ori    $t0,$zero,192
4:  mfc0   $t1,$9
    subu   $t1,$t1,$s3
    sltu   $t1,$t1,$t0
    bnez   $t1,4b
     nop
    /* The anchor and the first fetch share the opening row. The
       guarded read completes before the phase gate and timed call. */
    andi   $t0,$t8,CIR_ROW_PREPARE
    beqz   $t0,.Lcir_phase
     nop
    lw     $s6,-4($s7)
    sync
.Lcir_phase:
    li     $t9,CIR_RUN
    addiu  $t9,$t9,.Lcir_runway-cir_runner+20
    accu_count_phase_jump $s1
.Lcir_runway:
    .rept 5
    nop
    .endr
    b      .Lcir_open
     nop
.Lcir_open:
    cst_count3 $t2,$t3,$t4,1
    jalr   $s7
     nop
    cst_count3 $t5,$t6,$t7

    sw     $s2,CIR_BANK($s0)
    sw     $s3,CIR_BANK+4($s0)
    sw     $s4,CIR_FOUND($s0)
    sw     $t2,CIR_TIMED($s0)
    sw     $t3,CIR_TIMED+4($s0)
    sw     $t4,CIR_TIMED+8($s0)
    sw     $t5,CIR_TIMED+12($s0)
    sw     $t6,CIR_TIMED+16($s0)
    sw     $t7,CIR_TIMED+20($s0)
    sw     $t0,CIR_INNER($s0)
    sw     $t1,CIR_INNER+4($s0)
    sw     $s5,CIR_PRE_CODE($s0)
    sw     $s6,CIR_PRE_CODE+4($s0)
    sw     $v0,CIR_RETURN($s0)
    srl    $t0,$a1,29
    xori   $t0,$t0,4
    bnez   $t0,.Lcir_code_tags
     nop
    cache  0x05,0($a1)
    nop
    nop
    mfc0   $t0,$28
    nop
    nop
    sw     $t0,CIR_SINK_POST($s0)
.Lcir_code_tags:
    srl    $t0,$s7,29
    andi   $t0,$t0,1
    bnez   $t0,5f
     nop
    cache  0x04,0($s7)
    nop
    nop
    mfc0   $s5,$28
    nop
    nop
    cache  0x04,32($s7)
    nop
    nop
    mfc0   $s6,$28
    nop
    nop
    sw     $s5,CIR_POST_CODE($s0)
    sw     $s6,CIR_POST_CODE+4($s0)
    cache  0x04,64($s7)
    nop
    nop
    mfc0   $t0,$28
    nop
    nop
    sw     $t0,CIR_POST_CODE+8($s0)
5:  ld     $ra,64($sp)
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
    .org cir_runner + CIR_RUN_BYTES
    .section .rodata.accu64.after_scopes.tail.cache_index_tag_wrapper,"a",@progbits
    /* Install this image before seeding any tags. The uncached entry
       fills the cached issuer or warms the BANK and phase-gate lines. */
    .balign 32
cst_wrapper:
    move   $t1,$a1
    move   $a3,$a0
    lw     $t9,CST_ENTRY($a3)
    lw     $a0,CST_FIRST($a3)
    lw     $a1,CST_LAST($a3)
    lw     $a2,CST_STEP($a3)
    srl    $t0,$t9,29
    andi   $t0,$t0,1
    bnez   $t0,.Lcst_dmem
     nop
    cache  0x14,0($t9)
    cache  0x14,32($t9)
    jr     $t9
     move  $v0,$zero
.Lcst_dmem:
    move   $t8,$t9
    li     $t0,ACCU_SCRATCH_BASE+CST_WRAPPER_OFFSET
    addiu  $t9,$t0,.Lcst_gate-cst_wrapper
    addiu  $t4,$t0,.Lcst_end-cst_wrapper
    move   $t0,$t9
2:  cache  0x14,0($t0)
    addiu  $t0,$t0,32
    bne    $t0,$t4,2b
     nop
    jr     $t9
     move  $t5,$a3

    .balign 32
.Lcst_gate:
    /* Keep refresh enabled and let the rising BANK boundary settle.
       No MMIO access follows the phase gate before the DMEM close. */
    sru_refresh_poll
    beqz   $v1,.Lcst_no_bank
     nop
    sw     $v0,CST_BANK_LO($t5)
    sw     $t7,CST_BANK_HI($t5)
    addiu  $t0,$t7,CST_BANK_SETTLE
2:  mfc0   $t2,$9
    subu   $t2,$t2,$t0
    bltz   $t2,2b
     nop
    li     $t9,ACCU_SCRATCH_BASE+CST_WRAPPER_OFFSET
    addiu  $t9,$t9,.Lcst_runway-cst_wrapper+20
    move   $a3,$zero
    accu_count_phase_jump $t1
.Lcst_runway:
    .rept 5
    nop
    .endr
    b      .Lcst_open
     nop
.Lcst_open:
    mfc0   $v0,$9
    nop
    nop
    mfc0   $t0,$9
    nop
    nop
    nop
    nop
    mfc0   $t2,$9
    subu   $t0,$t0,$v0
    addiu  $t0,$t0,-1
    subu   $t2,$t2,$t1
    sll    $t2,$t2,1
    or     $v0,$t2,$t0
    jr     $t8
     move  $a3,$t5
.Lcst_no_bank:
    jr     $ra
     ori   $v0,$zero,1
    .balign 32
.Lcst_end:
    .org cst_wrapper + CST_WRAPPER_BYTES

    .set pop
