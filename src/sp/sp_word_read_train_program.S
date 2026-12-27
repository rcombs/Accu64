#include "sp_word_read_train_layout.h"

    .set noreorder
    .set noat
    .section .text.wrt_call,"ax",@progbits
    .globl wrt_call
    .ent wrt_call
wrt_call:
    addiu $sp,$sp,-32
    sd    $ra,16($sp)
    sd    $s0,24($sp)
    move  $s0,$a2
    /* stp_call and its sampler leave v1 alone after the target runs.
       Save the terminal Count only after the enclosing triplet closes. */
    jal   stp_call
     nop
    sw    $v1,0($s0)
    ld    $s0,24($sp)
    ld    $ra,16($sp)
    jr    $ra
     addiu $sp,$sp,32
    .end wrt_call

    .section .rodata.sp_word_read_train,"a",@progbits
    .balign 32
    .globl wrt_body,wrt_before,wrt_group,wrt_tail,wrt_end,wrt_patches
wrt_body:
    move  $t6,$zero
    move  $v0,$zero
    move  $t4,$zero
    move  $t5,$zero
wrt_before:
    nop                         /* Optional Count before the first address. */
wrt_group:
    .rept WRT_GROUPS
    addu  $t2,$a1,$zero          /* Fixed pointer or preceding word's bit 2. */
    move  $t3,$a0                /* Register sham or aligned LW at this PC. */
    nop
    nop
    andi  $t6,$t3,4              /* Consume after two intervening slots. */
    nop                         /* Swap with ANDI for three slots. */
    nop                         /* Optional Count after the first consumer. */
    sll   $v0,$v0,1
    xor   $v0,$v0,$t3
    .endr
    .if . - wrt_group != 4 * WRT_GROUP_WORDS * WRT_GROUPS
    .error "Word read train group size"
    .endif
wrt_tail:
    /* Preserve the inner stamps in HI/LO for the existing STP wrapper.
       The wrapper reads them only after the outer Count triplet closes. */
    mthi  $t4
    mtlo  $t5
    move  $v1,$zero             /* Optional terminal Count after the checksum. */
    jr    $ra
     nop
wrt_end:
    .org wrt_body + WRT_BODY_BYTES

wrt_patches:
    addu  $t2,$a1,$t6
    xor   $t3,$a0,$t6
    lw    $t3,0($t2)
    mfc0  $t4,$9
    mfc0  $t5,$9
    mfc0  $v1,$9
