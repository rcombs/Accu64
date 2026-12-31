#include "si_dma_count_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.si_dma_count,"a",@progbits
    .balign 32
    .globl sdc_worker, sdc_worker_end, sdc_count_write
sdc_worker:
    addiu   $sp,$sp,-72
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    move    $s0,$a0
    lw      $s1,SDC_ORIGIN($s0)
    lw      $s2,SDC_PLACE($s0)
    lui     $s3,0xa410
    lui     $s4,0xa480
    lw      $s5,SDC_COMMAND($s0)
    lui     $s6,0x1fc0
    ori     $s6,$s6,0x07c0
    lw      $s7,SDC_DELTA($s0)
    addu    $s5,$s5,$s4
    lw      $a1,SDC_WORD($s0)
    lw      $a2,SDC_DELAY($s0)
    lw      $a3,SDC_PHASE($s0)
    /* a1 is the uncached payload word. The separately placed ledger
       and the entire resident image are warm before the BANK bracket. */
    bal     .Llocation
     nop
.Llocation:
    addiu   $t0,$ra,sdc_worker-.Llocation
    addiu   $t1,$t0,sdc_worker_end-sdc_worker
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    move    $t0,$s0
    addiu   $t1,$s0,SDC_LIVE_BYTES
2:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,2b
     nop
    sync

    sru_refresh_poll
    beqz    $v1,.Lreturn
     nop
    sw      $v0,SDC_BANK_LO($s0)
    sw      $t7,SDC_BANK_HI($s0)
    lw      $t2,16($t9)
    sw      $t2,SDC_BANK($s0)
    ori     $t0,$zero,96
.Lsettle:
    addiu   $t0,$t0,-1
    bnez    $t0,.Lsettle
     nop
    /* The last ordinary RDRAM read primes the timed packet's row. */
    lw      $t2,128($a1)
    or      $t2,$t2,$zero
    bal     3f
     nop
3:  addiu   $t9,$ra,.Lrunway-3b+20
    accu_count_phase_jump $s1
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lopen
     nop
.Lopen:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    sw      $t0,SDC_OPEN($s0)
    sw      $t1,SDC_OPEN+4($s0)
    sw      $t2,SDC_OPEN+8($s0)
    lw      $t3,16($s3)
    sw      $t3,SDC_OPEN_CLOCK($s0)
    beqz    $s2,.Ldelay
     nop
    sw      $t3,SDC_LAUNCH_CLOCK($s0)
    mfc0    $t2,$9
    sw      $s6,0($s5)
    sw      $t2,SDC_LAUNCH_COUNT($s0)
    ori     $t1,$zero,SDC_AFTER
    bne     $s2,$t1,.Ldelay
     nop
    bal     .Lirq
     nop

.Ldelay:
    beqz    $a2,5f
     nop
4:  addiu   $a2,$a2,-1
    bnez    $a2,4b
     nop
5:  sltiu   $t0,$s2,SDC_TRANSFER
    bnez    $t0,6f
     nop
    lw      $t3,16($s3)
6:  mfc0    $t4,$13
    mfc0    $t0,$9
    /* CSS1 observes the earlier Count on a dependent instruction.
       Use the same settled GPR value in the seed and the ledger. */
    nop
    nop
    nop
    addu    $t1,$t0,$s7
    /* VR4300 UM §6.3.3. Keep the interlock and both local Count
       witnesses in registers until after the immediate SI cursor read. */
sdc_count_write:
    mtc0    $t1,$9
    nop
    nop
    nop
    mfc0    $t2,$9
    lw      $t5,0($s4)
    lw      $t6,16($s3)
    lw      $t7,24($s4)
    mfc0    $t8,$13
    lw      $v0,0($a1)
    or      $v0,$v0,$zero
    lw      $v1,16($s3)
    sw      $v1,SDC_DATA_CLOCK($s0)
    sw      $t3,SDC_BEFORE_CLOCK($s0)
    sw      $t4,SDC_BEFORE_CAUSE($s0)
    sw      $t0,SDC_BEFORE_COUNT($s0)
    sw      $t1,SDC_SEED($s0)
    sw      $t2,SDC_AFTER_COUNT($s0)
    sw      $t5,SDC_CURSOR($s0)
    sw      $t6,SDC_AFTER_CLOCK($s0)
    sw      $t7,SDC_STATUS($s0)
    sw      $t8,SDC_AFTER_CAUSE($s0)
    sw      $v0,SDC_DATA($s0)
    bnez    $s2,.Lfinish_wait
     ori    $t1,$zero,SDC_AFTER
    lw      $t3,16($s3)
    sw      $t3,SDC_LAUNCH_CLOCK($s0)
    mfc0    $t2,$9
    sw      $s6,0($s5)
    sw      $t2,SDC_LAUNCH_COUNT($s0)
.Lfinish_wait:
    beq     $s2,$t1,.Lrepair
     nop
    bal     .Lirq
     nop
.Lrepair:
    lw      $t2,16($s3)
    mfc0    $t0,$9
    beqz    $s7,.Lrestored
     sw     $t2,SDC_FINAL_CLOCK($s0)
    nop
    /* Undo the small deliberate shift before ordinary callers resume.
       The added clocks account for the two read/write instruction gaps. */
    subu    $t1,$t0,$s7
    addiu   $t1,$t1,4
    mtc0    $t1,$9
    nop
    nop
    nop
.Lrestored:
    mfc0    $t1,$9
    sw      $t0,SDC_REPAIR_COUNT($s0)
    sw      $t1,SDC_FINAL_COUNT($s0)
    ori     $v0,$zero,1
    sw      $v0,SDC_DONE($s0)
.Lreturn:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    jr      $ra
     addiu  $sp,$sp,72

    /* Only SI is unmasked at MI. Cached Cause polling steers no RCP
       traffic and has an instruction-count timeout in either epoch. */
.Lirq:
    ori     $t5,$zero,8192
    mfc0    $t1,$9
7:  mfc0    $t2,$13
    mfc0    $t3,$9
    andi    $t2,$t2,0x0400
    bnez    $t2,8f
     addiu  $t5,$t5,-1
    move    $t1,$t3
    bnez    $t5,7b
     nop
    jr      $ra
     nop
8:  lw      $t0,16($s3)
    sw      $t1,SDC_IRQ_LO($s0)
    sw      $t3,SDC_IRQ_HI($s0)
    sw      $t0,SDC_IRQ_CLOCK($s0)
    jr      $ra
     sw     $t2,SDC_IRQ_SEEN($s0)
    .balign 32,0
sdc_worker_end:
    .set pop
