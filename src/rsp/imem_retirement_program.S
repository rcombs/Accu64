/* The head starts at 0x520. Every row keeps the head, workload and tail
 * at the same addresses so an active IMEM refill can replace them safely. */
    .section .rodata
    .set push
    .set noreorder
    .balign 4
    .globl accu_imem_retire_head, accu_imem_retire_head_end
accu_imem_retire_head:
    ori     $10, $0, 2048
1:
    addiu   $10, $10, -1
    bne     $10, $0, 1b
     nop
    lw      $8, 0x100($0)
    lw      $9, 0x104($0)
    ori     $10, $0, 0x1000
    mtc0    $10, $0
    mtc0    $8, $1
    addiu   $10, $0, -2
    mtc0    $10, $2              /* The same launch PC and descriptor as #396. */
    ori     $10, $0, 256
    ori     $12, $0, 0x4a3c
    mfc0    $14, $1              /* Initial cursor, exported after drain. */
accu_imem_retire_head_end:

    .globl accu_imem_retire_taken, accu_imem_retire_linear, accu_imem_retire_idle
accu_imem_retire_taken:
2:
    addiu   $10, $10, -1
    bne     $10, $0, 2b
     nop
accu_imem_retire_linear:
    addiu   $10, $10, -1
    sltu    $12, $0, $10         /* Same dependency and test as BNE. */
    nop
accu_imem_retire_idle:
    ori     $13, $0, 2
    mtc0    $13, $4              /* HALT. The CPU releases the RSP at a fixed Count. */
    nop

    .globl accu_imem_retire_exit, accu_imem_retire_tail, accu_imem_retire_tail_end
accu_imem_retire_exit:
    j       0x200
     nop
accu_imem_retire_tail:
    or      $13, $10, $0         /* Verify the final counter without touching DMEM yet. */
    ori     $10, $0, 0x1800
    mtc0    $10, $0
    mtc0    $9, $1
    ori     $10, $0, 2047
    mfc0    $11, $1             /* Same pre-WR_LEN observation as #396. */
    mtc0    $10, $3
    mfc0    $10, $5
    sw      $10, 0x108($0)
3:
    mfc0    $10, $6
    bne     $10, $0, 3b
     nop
    sw      $11, 0x110($0)
    sw      $12, 0x114($0)
    sw      $13, 0x118($0)
    sw      $14, 0x11c($0)
    sw      $9, 0x10c($0)
    break   0
accu_imem_retire_tail_end:
    .set pop
