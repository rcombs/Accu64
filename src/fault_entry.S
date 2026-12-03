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
