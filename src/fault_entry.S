#include "entry_refresh.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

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
    .equ DCACHE_BYTES, 0x2000
    .equ DCACHE_LINE, 16
    .equ ICACHE_BYTES, 0x4000
    .equ ICACHE_LINE, 32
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
    /* Keep the Count origin and RCP flag in a caller-saved register
     * across the cache sweep and the RI gate. */
    move  $at,$a3
    dsrl  $a3,$a3,ACCU_ENTRY_TIMING_MODE_SHIFT
    andi  $a3,$a3,3
    lui   $sp,%hi(accu_test_stack_top)
    addiu $sp,$sp,%lo(accu_test_stack_top)
    move  $a0,$a1

    /* Keep interrupt handlers out of the preparation. The test still
     * receives the caller's Status, including its interrupt policy. */
    mfc0  $t8,$12
    li    $t0,~1
    and   $t0,$t8,$t0
    lui   $t1,0x2000         /* Enable COP1 while initializing FCSR. */
    or    $t0,$t0,$t1
    mtc0  $t0,$12
    mtc0  $zero,$18          /* Disable address watchpoints. */
    mtc0  $zero,$19
    mtc0  $zero,$17
    sync
    ctc1  $zero,$31          /* Round to nearest, exception enables clear. */
    mthi  $zero
    mtlo  $zero

    /* ERET clears the VR4300 reservation. Keep the caller's EPC and save
     * this step for normal kernel entry with ERL clear. */
    andi  $t0,$t8,4
    bnez  $t0,.Lentry_cpu_ready
     dmfc0 $t1,$14
    la    $t0,.Lentry_unlinked
    mtc0  $t0,$14
    nop
    nop
    nop
    eret
     nop
.Lentry_unlinked:
    dmtc0 $t1,$14
.Lentry_cpu_ready:

    /* Publish dirty lines, including the saved frame, then start with
     * invalid D-cache tags. There are no cached data accesses before entry. */
    lui   $t0,0x8000
    addiu $t1,$t0,DCACHE_BYTES
.Lentry_sweep_d:
    cache 0x01,0($t0)
    addiu $t0,$t0,DCACHE_LINE
    bne   $t0,$t1,.Lentry_sweep_d
     nop
    sync

    /* Warm the chosen tail. The I-cache sweep starts just past it and goes
     * around the index space to its first line, leaving only the tail hot. */
    la    $t0,.Lentry_tail
    dsrl  $t3,$at,ACCU_ENTRY_TIMING_RCP_SHIFT
    beqz  $t3,.Lentry_warm_default
     nop
    la    $t1,.Lentry_rcp_end
    b     .Lentry_warm
     nop
.Lentry_warm_default:
    la    $t1,.Lentry_end
    beqz  $a3,.Lentry_warm
     nop
    la    $t1,.Lentry_refresh_end
    li    $t3,ACCU_ENTRY_PHASE_GROUP
    bne   $a3,$t3,.Lentry_warm
     nop
    la    $t1,.Lentry_group_end
.Lentry_warm:
    cache 0x14,0($t0)
    addiu $t0,$t0,ICACHE_LINE
    bne   $t0,$t1,.Lentry_warm
     nop
    la    $t2,.Lentry_tail+ICACHE_BYTES
    b     .Lentry_tail
     nop

    .balign ICACHE_LINE
.Lentry_tail:
.Lentry_sweep_i:
    cache 0x00,0($t0)
    addiu $t0,$t0,ICACHE_LINE
    bne   $t0,$t2,.Lentry_sweep_i
     nop
    sync

    li    $t0,ACCU_ENTRY_PHASE_GROUP
    /* Reset the COP0 tag operand after the final cache instruction. */
    beq   $a3,$t0,.Lentry_group
     mtc0 $zero,$28
    bnez  $a3,.Lentry_anchor
     nop

.Lentry_rows:
    /* In each MiB, read the adjacent row before the baseline row. On the
     * qualified NEC layout, this displaces an already-open modified row
     * before the baseline read. Keep refresh running. */
    lui   $t0,0xa000
    lui   $t1,0x0010
    addu  $t2,$t0,$a2
.Lentry_prime:
    lw    $t4,0x800($t0)
    move  $t4,$t4           /* Wait for the adjacent-row load. */
    lw    $t3,0($t0)
    addu  $t0,$t0,$t1
    sltu  $t4,$t0,$t2
    bnez  $t4,.Lentry_prime
     nop
    move  $t4,$t3

    bnez  $a3,.Lentry_refresh_gate
     nop

.Lentry_phase:
    dsrl  $t0,$at,ACCU_ENTRY_TIMING_RCP_SHIFT
    bnez  $t0,.Lentry_rcp_phase
     nop
    /* A three-clock gap gives a delta of one or two Count ticks.
     * Pad the second case by one clock after the final RAM read. */
    mfc0  $t0,$9
    nop
    nop
    mfc0  $t1,$9
    nop
    nop
    subu  $t0,$t1,$t0
    andi  $t0,$t0,1
    bnez  $t0,.Lentry_call
     nop
    nop
.Lentry_call:
    mtc0  $t8,$12
    nop
    nop
    nop
    jalr  $t9
     nop
    move  $v0,$zero
.Lentry_return:
    move  $sp,$s0
    ld    $s0,0($sp)
    ld    $ra,8($sp)
    jr    $ra
     addiu $sp,$sp,16
    .balign ICACHE_LINE
.Lentry_end:

.Lentry_anchor:
    move  $a1,$t9
    sru_refresh_poll ACCU_ENTRY_REFRESH_POLL_LIMIT
    move  $t9,$a1
    beqz  $v1,.Lentry_timeout
     move $t5,$t7
    subu  $t0,$t7,$v0
    sltiu $t0,$t0,ACCU_ENTRY_REFRESH_EDGE_WIDTH+1
    bnez  $t0,.Lentry_rows
     nop
    b     .Lentry_anchor_error
     li   $v0,ACCU_ENTRY_REFRESH_MISSED

.Lentry_timeout:
    li    $v0,ACCU_ENTRY_REFRESH_TIMEOUT
.Lentry_anchor_error:
    li    $t0,ACCU_ENTRY_PHASE_GROUP
    beq   $a3,$t0,.Lentry_abort
     nop
    b     .Lentry_rows
     move $a3,$zero

.Lentry_refresh_gate:
    /* Check BANK again at +512. Allow the read to finish before the final
     * Count-only gate. The RI configuration is read-only throughout. */
    addiu $t6,$t5,ACCU_ENTRY_REFRESH_CHECK
    mfc0  $t0,$9
    nop
    subu  $t0,$t0,$t6
    bgtz  $t0,.Lentry_missed
     lui  $t7,0xa470
.Lentry_wait_check:
    mfc0  $t0,$9
    nop
    subu  $t0,$t0,$t6
    bltz  $t0,.Lentry_wait_check
     nop
    lw    $t0,16($t7)
    lui   $t1,3
    and   $t0,$t0,$t1
    bne   $t0,$t1,.Lentry_missed
     addiu $t6,$t5,ACCU_ENTRY_REFRESH_RELEASE
    mfc0  $t0,$9
    nop
    subu  $t0,$t0,$t6
    bgtz  $t0,.Lentry_missed
     nop
.Lentry_wait_release:
    mfc0  $t0,$9
    nop
    subu  $t0,$t0,$t6
    bltz  $t0,.Lentry_wait_release
     nop
    b     .Lentry_phase
     nop

.Lentry_missed:
    li    $t0,ACCU_ENTRY_PHASE_GROUP
    bne   $a3,$t0,.Lentry_phase
     nop
    li    $v0,ACCU_ENTRY_REFRESH_MISSED
.Lentry_abort:
    mtc0  $t8,$12
    nop
    nop
    b     .Lentry_return
     nop
    .balign ICACHE_LINE
.Lentry_refresh_end:

.Lentry_group:
    /* A falling BANK observation starts the low half, whose REF_ROW
     * selects the upcoming rising burst. Keep the unicast register mode
     * local to the read sequence and restore it before memory accesses. */
    lui   $t2,0xa470
    lui   $t1,1
    lui   $k0,0xa430
    mfc0  $t0,$9
    li    $k1,ACCU_ENTRY_GROUP_BUDGET
    addu  $k1,$k1,$t0
.Lentry_group_seek:
    lw    $t0,16($t2)
.Lentry_group_fall:
    lw    $t4,16($t2)
    mfc0  $t5,$9
    subu  $t3,$t5,$k1
    bgez  $t3,.Lentry_timeout
     xor  $t3,$t0,$t4
    and   $t3,$t3,$t1
    beqz  $t3,.Lentry_group_fall
     move $t0,$t4
    and   $t3,$t4,$t1
    bnez  $t3,.Lentry_group_fall
     addiu $t5,$t5,ACCU_ENTRY_GROUP_SETTLE
.Lentry_group_settle:
    mfc0  $t0,$9
    nop
    subu  $t0,$t0,$t5
    bltz  $t0,.Lentry_group_settle
     nop

    lw    $t0,0($k0)
    andi  $t3,$t0,0x200
    bnez  $t3,.Lentry_missed
     andi $t6,$t0,0x7f
    ori   $t7,$t6,0x2000
    ori   $t6,$t6,0x1000
    li    $v0,0xa3f00014
    srl   $v1,$a2,21
    li    $t3,ACCU_ENTRY_GROUP_REF_MASK
    li    $t4,ACCU_ENTRY_GROUP_REF_ROW
    sw    $t7,0($k0)
    sync
.Lentry_group_device:
    lw    $t0,0($v0)
    and   $t0,$t0,$t3
    bne   $t0,$t4,.Lentry_group_next
     addiu $v0,$v0,0x800
    addiu $v1,$v1,-1
    bnez  $v1,.Lentry_group_device
     nop
    sw    $t6,0($k0)
    sync
    lw    $t0,16($t2)
    and   $t0,$t0,$t1
    beqz  $t0,.Lentry_anchor
     nop
    b     .Lentry_group_seek
     nop
.Lentry_group_next:
    sw    $t6,0($k0)
    sync
    b     .Lentry_group_seek
     nop
    .balign ICACHE_LINE
.Lentry_group_end:

.Lentry_rcp_phase:
    /* Relative opening 0 selects the even Count half of the calibrated
     * DPC residue. The unsigned Count delta also covers one rollover. */
    move  $a1,$t9
    la    $t9,.Lentry_rcp_runway+20
    move  $a3,$zero
    accu_count_phase_jump $at
.Lentry_rcp_runway:
    .rept 5
    nop
    .endr
    b     .Lentry_rcp_call
     nop
.Lentry_rcp_call:
    /* Eight clocks to the jump, matching the sampler's opening stamp. */
    move  $t9,$a1
    nop
    nop
    nop
    mtc0  $t8,$12
    nop
    nop
    nop
    jalr  $t9
     nop
    b     .Lentry_return
     move $v0,$zero
    .balign ICACHE_LINE
.Lentry_rcp_end:
    .end accu_call_test_on_stack
