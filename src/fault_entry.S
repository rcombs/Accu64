    .section .text.accu_fault_entry,"ax",@progbits
    .set noreorder
    .set noat
    .globl accu_fault_entry
    .ent accu_fault_entry
accu_fault_entry:
    lui  $k0,%hi(accu_fault_sp)
    lw   $sp,%lo(accu_fault_sp)($k0)
    j    accu_fault_jump
     nop
    .end accu_fault_entry

    .section .accu64_guarded_call.text,"ax",@progbits
    .globl accu_call_test_on_stack
    .ent accu_call_test_on_stack
accu_call_test_on_stack:
    /* Save the caller's frame on its own stack. A guarded fault bypasses
     * this epilogue and restores the checkpoint through accu_fault_entry. */
    addiu $sp,$sp,-16
    sd    $s0,0($sp)
    sd    $ra,8($sp)
    move  $s0,$sp
    move  $t9,$a0
    lui   $t0,%hi(accu_test_stack_top)
    move  $a0,$a1
    jalr  $t9
     addiu $sp,$t0,%lo(accu_test_stack_top)
    move  $sp,$s0
    ld    $s0,0($sp)
    ld    $ra,8($sp)
    jr    $ra
     addiu $sp,$sp,16
    .end accu_call_test_on_stack
