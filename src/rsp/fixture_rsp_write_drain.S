#include "rsp_write_drain_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.114.sp_drain_cursor,"a",@progbits
    .balign 16
    .globl accu_sp_drain_rsp, accu_sp_drain_rsp_end
    .globl accu_sp_drain_rsp_pre, accu_sp_drain_rsp_offer, accu_sp_drain_rsp_post
    .globl accu_sp_drain_rsp_wait, accu_sp_drain_rsp_break
    .globl accu_sp_drain_queue, accu_sp_drain_queue_end, accu_sp_drain_phase, accu_sp_drain_phase_end
accu_sp_drain_rsp:
    lw      $1,SWD_INPUT($zero)
    lw      $2,SWD_INPUT+4($zero)
    lw      $3,SWD_INPUT+8($zero)
    ori     $4,$zero,SWD_LOCAL0
    ori     $5,$zero,SWD_LOCAL1
.globl accu_sp_drain_rsp_second_length
accu_sp_drain_rsp_second_length:
    ori     $6,$zero,87
    ori     $8,$zero,0x400       /* SET_SIG0 */
    ori     $9,$zero,0x1000      /* SET_SIG1 */
    ori     $10,$zero,0x10      /* SET_INTR */
    .rept 48
    nop
    .endr
    mtc0    $4,$0
    mtc0    $1,$1
accu_sp_drain_rsp_pre:
    mtc0    $8,$4
accu_sp_drain_rsp_offer:
    mtc0    $2,$3
accu_sp_drain_rsp_post:
    mtc0    $9,$4
    .rept SWD_WINDOW - 1
    nop
    .endr
accu_sp_drain_rsp_wait:
    mfc0    $11,$6
    bnez    $11,accu_sp_drain_rsp_wait
     nop
accu_sp_drain_rsp_break:
    break   0
accu_sp_drain_rsp_end:

accu_sp_drain_queue:
    mtc0    $5,$0
    mtc0    $3,$1
    mtc0    $6,$3
accu_sp_drain_queue_end:

    /* Relocated into the quiet window. Its loop keeps the first BUSY
       read and all repeat reads at the same relative instructions. */
accu_sp_drain_phase:
1:  mfc0    $11,$6
    bnez    $11,1b
     nop
.globl accu_sp_drain_phase_signal
accu_sp_drain_phase_signal:
    mtc0    $10,$4
accu_sp_drain_phase_end:

    .balign 32
    .globl accu_sp_drain_cpu, accu_sp_drain_cpu_end, accu_sp_drain_cpu_release
    .globl accu_sp_drain_cpu_regs, accu_sp_drain_cpu_backing, accu_sp_drain_cpu_irq
accu_sp_drain_cpu:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    move    $s0,$a0
    addiu   $t0,$a1,SWD_CODE_BYTES
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t0,1b
     nop
    sync
    lw      $t6,SWD_CPU_MODE($s0)
    lw      $t7,SWD_AGE($s0)
    lw      $t8,SWD_ADDR($s0)
    lui     $s1,0xa440
    lui     $s2,0xa404
    mfc0    $t9,$9
    lui     $a3,%hi(SWD_EDGE_LIMIT)
    addiu   $a3,$a3,%lo(SWD_EDGE_LIMIT)
    lw      $t0,16($s1)
    move    $s6,$t9
.Ledge:
    mfc0    $t1,$9
    lw      $t2,16($s1)
    mfc0    $s5,$9
    andi    $t3,$t0,0x3fe
    xori    $t3,$t3,SWD_LINE-2
    andi    $t4,$t2,0x3fe
    xori    $t4,$t4,SWD_LINE
    or      $t3,$t3,$t4
    beqz    $t3,.Lanchor
     subu   $t4,$s5,$t9
    sltu    $t4,$t4,$a3
    beqz    $t4,.Ltimeout
     move   $t0,$t2
    b       .Ledge
     move   $s6,$t1
.Ltimeout:
    b       .Lreturn
     ori    $v0,$zero,1
.Lanchor:
    /* The previous observation's low Count was retained in s6. */
    sll     $s7,$t0,16
    or      $s7,$s7,$t2
    ori     $t0,$zero,1
    addiu   $t1,$s5,SWD_RELEASE_AGE
2:  mfc0    $s3,$9
    subu    $t2,$s3,$t1
    bltz    $t2,2b
     nop
accu_sp_drain_cpu_release:
    sw      $t0,16($s2)
    sync
    mfc0    $s4,$9
    move    $t3,$zero
    move    $t4,$zero
    addiu   $t0,$t6,-SWD_IRQ
    beqz    $t0,accu_sp_drain_cpu_irq
     nop
    addu    $t7,$t7,$s3
3:  mfc0    $t0,$9
    subu    $t0,$t0,$t7
    bltz    $t0,3b
     nop
    beqz    $t6,accu_sp_drain_cpu_regs
     addiu  $t0,$t6,-SWD_BACKING
    beqz    $t0,accu_sp_drain_cpu_backing
     nop
    addiu   $t0,$t6,-SWD_DRAM
    beqz    $t0,.Ldram
     nop
    mfc0    $a0,$9
    ori     $a2,$zero,0x6ce2
    b       .Lsingle
     mfc0   $a1,$9

accu_sp_drain_cpu_regs:
    mfc0    $a0,$9
    lw      $a2,24($s2)          /* DMA_BUSY */
    mfc0    $a1,$9
    mfc0    $a3,$9
    lw      $v1,20($s2)          /* DMA_FULL */
    mfc0    $v0,$9
    mfc0    $t0,$9
    lw      $t2,4($s2)           /* SP_DRAM_ADDR */
    b       .Lpark
     mfc0   $t1,$9
accu_sp_drain_cpu_backing:
    mfc0    $a0,$9
    .globl accu_sp_drain_cpu_access
accu_sp_drain_cpu_access:
    ld      $a2,0($t8)
    b       .Lsingle
     mfc0   $a1,$9
.Ldram:
    mfc0    $a0,$9
    lw      $a2,4($s2)
    b       .Lsingle
     mfc0   $a1,$9
accu_sp_drain_cpu_irq:
    mfc0    $a0,$9
    mfc0    $a2,$13
    mfc0    $a1,$9
    andi    $t0,$a2,0x400
    bnez    $t0,.Lsingle
     subu   $t0,$a1,$s3
    move    $t3,$a0
    sltiu   $t0,$t0,SWD_IRQ_LIMIT
    bnez    $t0,accu_sp_drain_cpu_irq
     move   $t4,$a1
.Lsingle:
    move    $a3,$zero
    move    $v0,$zero
    move    $v1,$zero
    move    $t0,$zero
    move    $t1,$zero
    move    $t2,$zero
.Lpark:
    addiu   $t7,$s3,SWD_PARK_AGE
4:  mfc0    $t5,$9
    subu    $t5,$t5,$t7
    bltz    $t5,4b
     nop
    srl     $t5,$s7,16
    sw      $t5,SWD_EDGE($s0)
    andi    $t5,$s7,0xffff
    sw      $t5,SWD_EDGE+4($s0)
    sw      $s6,SWD_EDGE+8($s0)
    sw      $s5,SWD_EDGE+12($s0)
    sw      $s3,SWD_RELEASE($s0)
    sw      $s4,SWD_RELEASE+4($s0)
    sw      $a0,SWD_SAMPLE($s0)
    sw      $a1,SWD_SAMPLE+4($s0)
    sw      $a2,SWD_SAMPLE+8($s0)
    sw      $a3,SWD_SAMPLE+12($s0)
    sw      $v0,SWD_SAMPLE+16($s0)
    sw      $v1,SWD_SAMPLE+20($s0)
    sw      $t0,SWD_SAMPLE+24($s0)
    sw      $t1,SWD_SAMPLE+28($s0)
    sw      $t2,SWD_SAMPLE+32($s0)
    sw      $t3,SWD_NEGATIVE($s0)
    sw      $t4,SWD_NEGATIVE+4($s0)
    dsrl32  $t5,$a2,0
    sw      $t5,SWD_QWORD_HI($s0)
    move    $v0,$zero
.Lreturn:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     addiu   $sp,$sp,64
    .org accu_sp_drain_cpu + SWD_CODE_BYTES,0
accu_sp_drain_cpu_end:
    .set pop
