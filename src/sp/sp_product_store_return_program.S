#include "sp_product_store_return_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set noreorder
    .set noat
    .section .rodata.sp_product_store_return,"a",@progbits
    .balign 32
    .globl psr_runner, psr_gate

psr_runner:
    /* Both hot Count triplets stay in registers (VR4300 UM §6.3.3).
       The entire RAM path and its private save/result lines are warm.
       The interval itself touches only the selected uncached IMEM. */
    sd    $ra,PSR_SAVE($a0)
    sd    $s0,PSR_SAVE+8($a0)
    sd    $s1,PSR_SAVE+16($a0)
    sd    $s2,PSR_SAVE+24($a0)
    sd    $s3,PSR_SAVE+32($a0)
    sd    $s4,PSR_SAVE+40($a0)
    sd    $s5,PSR_SAVE+48($a0)
    sd    $s6,PSR_SAVE+56($a0)
    sd    $s7,PSR_SAVE+64($a0)
    move  $s0,$a0
    lw    $s1,PSR_ORIGIN($s0)
    lw    $s2,PSR_PHASE($s0)
    lw    $a0,PSR_CALLS($s0)
    li    $a1,PSR_DATA
    li    $s4,PSR_TARGET
    li    $t2,PSR_RUNNER
    addiu $t3,$t2,SCT_RUNNER_BYTES
1:  cache 0x14,0($t2)
    addiu $t2,$t2,32
    bne   $t2,$t3,1b
     nop
    move  $t2,$s0
    addiu $t3,$s0,PSR_LIVE_BYTES
1:  lw    $zero,0($t2)
    addiu $t2,$t2,16
    bne   $t2,$t3,1b
     nop

    /* Acquire a fresh rising edge after all cache fills. Both witnesses
       go to the warmed private lines. Refresh stays enabled throughout. */
    sru_refresh_poll 1024
    sw    $v0,PSR_BANK($s0)
    sw    $t7,PSR_BANK+4($s0)
    beqz  $v1,.Lrestore
psr_gate:
     addiu $s3,$t7,PSR_GATE_AGE
    lw    $t4,16($t9)
    sw    $t4,PSR_RI_OPEN($s0)
    li    $t2,PSR_A
    li    $t5,PSR_LO
    mthi  $zero
    move  $s6,$zero
    move  $s7,$zero
    mtlo  $zero
1:  mfc0  $t0,$9
    subu  $t0,$t0,$s3
    bltz  $t0,1b
     nop
    move  $a3,$s2
    li    $t9,PSR_RUNNER
    addiu $t9,$t9,.Lpad-psr_runner+20
    accu_count_phase_jump $s1
.Lpad:
    .space 20,0
    b     .Lopen
     nop
.Lopen:
    /* The phase gate uses t3 and t4. Six fixed hot instructions
       prepare the remaining operands and retain the selected phase. */
    li    $t3,PSR_B
    li    $t4,PSR_HI
    nop
    nop
    mfc0  $t0,$9
    nop
    nop
    mfc0  $t1,$9
    nop
    nop
    nop
    nop
    mfc0  $a2,$9
    nop
    nop
    jalr  $s5,$s4
     nop
    mfc0  $t8,$9
    nop
    nop
    mfc0  $t9,$9
    nop
    nop
    mfc0  $a3,$9
    /* This RI sample closes the BANK witness after the timed bracket,
       before RAM stores or return to C can extend that witness. */
    lui   $s1,0xa470
    lw    $s2,16($s1)
    mfc0  $s3,$9
    sw    $s2,PSR_RI_CLOSE($s0)
    sw    $s3,PSR_RI_STAMP($s0)
    sw    $t0,PSR_OPEN($s0)
    sw    $t1,PSR_OPEN+4($s0)
    sw    $a2,PSR_OPEN+8($s0)
    sw    $t8,PSR_CLOSE($s0)
    sw    $t9,PSR_CLOSE+4($s0)
    sw    $a3,PSR_CLOSE+8($s0)
    sw    $v0,PSR_LOAD_LO($s0)
    sw    $v1,PSR_LOAD_HI($s0)
    sw    $t6,PSR_PRODUCT_HI($s0)
    sw    $t7,PSR_PRODUCT_LO($s0)
    sw    $ra,PSR_LINK_OUT($s0)
    sw    $s7,PSR_RETURNED($s0)
    sw    $s6,PSR_MISMATCH($s0)
    addiu $t2,$zero,1
    sw    $t2,PSR_DONE($s0)
.Lrestore:
    ld    $ra,PSR_SAVE($s0)
    ld    $s1,PSR_SAVE+16($s0)
    ld    $s2,PSR_SAVE+24($s0)
    ld    $s3,PSR_SAVE+32($s0)
    ld    $s4,PSR_SAVE+40($s0)
    ld    $s5,PSR_SAVE+48($s0)
    ld    $s6,PSR_SAVE+56($s0)
    ld    $s7,PSR_SAVE+64($s0)
    jr    $ra
     ld   $s0,PSR_SAVE+8($s0)
    .org psr_runner+SCT_RUNNER_BYTES

    /* These encodings are assembled for their copy destination. J and
       JAL retain the high PC bits of the uncached IMEM caller. */
    .macro imem_jump opcode, target
    .word ((\opcode) << 26) | (((\target) & 0x0ffffffc) >> 2)
    .endm

    .macro reload_pair lag
    .rept \lag
    nop
    .endr
    lw    $v0,4($a1)          /* Reverse the leaf's store order. */
    lw    $v1,0($a1)
    xor   $a3,$v0,$t5
    xor   $s1,$v1,$t4
    .rept (2-\lag)
    nop
    .endr
    .endm

    .macro caller_check link, repeat
    or    $s6,$s6,$a3
    or    $s6,$s6,$s1
    xor   $a3,$t6,$t4
    xor   $s1,$t7,$t5
    or    $s6,$s6,$a3
    or    $s6,$s6,$s1
    li    $s1,\link
    xor   $a3,$ra,$s1
    or    $s6,$s6,$a3
    addiu $a0,$a0,-1
    bnez  $a0,\repeat
     nop
    jr    $s5
     nop
    .endm

    .globl psr_image,psr_reload,psr_reload1,psr_reload2,psr_leaf
    .globl psr_alu,psr_hi_pre,psr_lo_pre,psr_no_store,psr_jump,psr_gap
    .globl psr_early,psr_delay
psr_image:
.Lcall:
    imem_jump 3,PSR_TARGET+PSR_LEAF_OFFSET
     nop
psr_reload:
    reload_pair 0
    caller_check PSR_LINK,.Lcall
    .org psr_image+PSR_LEAF_OFFSET
psr_leaf:
    multu $t2,$t3
    mfhi  $t6
    sw    $t6,0($a1)
    mflo  $t7
    sw    $t7,4($a1)
    jr    $ra
     addiu $s7,$s7,1
    nop
    .org psr_image+PSR_IMAGE_BYTES

psr_reload1:
    reload_pair 1
psr_reload2:
    reload_pair 2

#include "sp_return_lsu_followers_program.inc"

/* The sham preserves producer destinations and stored data. Each store
   source can also be held independent while both moves still execute. */
psr_alu:
    nop
    move  $t6,$t4
    sw    $t6,0($a1)
    move  $t7,$t5
psr_hi_pre:
    sw    $t4,0($a1)
psr_lo_pre:
    sw    $t5,4($a1)
psr_no_store:
    nop
psr_jump:
    imem_jump 2,PSR_LINK
psr_gap:
    sw    $t7,4($a1)
    nop
    jr    $ra
     addiu $s7,$s7,1

    .macro early_product in_delay
    multu $t2,$t3
    mflo  $t7
    mfhi  $t6
    sw    $t6,0($a1)
    .if \in_delay
    addiu $s7,$s7,1
    jr    $ra
     sw   $t7,4($a1)
    .else
    sw    $t7,4($a1)
    jr    $ra
     addiu $s7,$s7,1
    .endif
    nop
    .endm
psr_early:
    early_product 0
psr_delay:
    early_product 1

    /* The caller overwrites a3 at its first data check. The replacement
       reads operands established before the timed interval. */
    .globl psr_independent
psr_independent:
    addu  $a3,$t4,$t5

    .globl psr_return_reg,psr_return_late
psr_return_reg:
    /* Keep the existing value checks and register destinations. The
       independent IMEM backing-word checks still run after the bracket. */
    addu  $v0,$t5,$zero
    addu  $v1,$t4,$zero
psr_return_late:
    addu  $a3,$t4,$t5
    addu  $s1,$t4,$t5
    lw    $v0,4($a1)
    lw    $v1,0($a1)
    xor   $a3,$v0,$t5
    xor   $s1,$v1,$t4

    /* The first word redirects to one of three target PCs. Always link
       from +0x14 and always enter the original leaf at +0x100.
       See VR4300 UM §4.2 for execution of the branch and JAL slots. */
    .globl pcp_caller, pcp_caller_end, pcp_prefix_store, pcp_branches, pcp_gate
pcp_caller:
    b     .Lgap0
     addu $a3,$t4,$t5
.Lgap2:
    addu  $a3,$t4,$t5
.Lgap1:
    addu  $a3,$t4,$t5
.Lgap0:
    addu  $a3,$t4,$t5
    imem_jump 3,PSR_TARGET+PSR_LEAF_OFFSET
     addu $s1,$t4,$t5
    addu  $v0,$t5,$zero
    addu  $v1,$t4,$zero
    xor   $a3,$v0,$t5
    xor   $s1,$v1,$t4
    nop
    nop
    caller_check PCP_LINK,pcp_caller
pcp_caller_end:

pcp_prefix_store:
    sw    $t4,PCP_WORD_OFFSET($a1)
pcp_branches:
    /* Branch encodings relative to the destination's first word.
       The straight-line control matches gap 2's executed word count. */
    .word 0x10000003, 0x10000002, 0x10000001
    addu  $a3,$t4,$t5
pcp_gate:
    addiu $s3,$t7,PCP_GATE_AGE
