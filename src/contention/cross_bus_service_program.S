#include "cross_bus_service_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.cross_bus_cpu,"a",@progbits
    .balign 32
    .globl cbs_start,cbs_end,cbs_release,cbs_write,cbs_read
cbs_start:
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
    li      $s5,CBS_CODE
    move    $t0,$s5
    addiu   $t1,$s5,cbs_end-cbs_start
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    move    $t0,$s0
    addiu   $t1,$s0,CBS_SIZE
2:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    sltu    $t2,$t0,$t1
    bnez    $t2,2b
     nop
    lw      $s1,CBS_ORIGIN($s0)
    sync
    sru_refresh_poll
    beqz    $v1,.Lreturn
     move   $s6,$t7
    sw      $v0,CBS_EDGE_LO($s0)
    sw      $s6,CBS_EDGE_HI($s0)
    lw      $t0,16($t9)
    sw      $t0,CBS_RI($s0)
    addiu   $s6,$s6,192
7:  mfc0    $t0,$9
    subu    $t0,$t0,$s6
    bltz    $t0,7b
     nop

    /* Same final uncached setup address in each row geometry. No
       ledger spill or refill is needed after this dependent prime. */
    lw      $t3,CBS_PRIME($s0)
    mfc0    $t0,$9
    lw      $t1,0($t3)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    sw      $t0,CBS_PRIME_LO($s0)
    sw      $t2,CBS_PRIME_HI($s0)
    sw      $t1,CBS_PRIME_VALUE($s0)

    lw      $a3,CBS_PHASE($s0)
    addiu   $t9,$s5,.Lrunway-cbs_start+20
    accu_count_phase_jump $s1
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lrelease
     lui    $t2,0xa404
.Lrelease:
    /* VR4300 UM §6.3.3. The Count triplet resolves the first
       half-cycle at SP clear-HALT, as in DBR1. */
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $s6,$9
    ori     $t0,$zero,1
cbs_release:
    sw      $t0,16($t2)
    sync
    mfc0    $s7,$9
    sw      $t3,CBS_RELEASE($s0)
    sw      $t4,CBS_RELEASE+4($s0)
    sw      $s6,CBS_RELEASE+8($s0)
    sw      $s7,CBS_RELEASE_CLOSE($s0)

    lw      $s3,CBS_COUNT($s0)
    sll     $t0,$s3,3
    sll     $s3,$s3,5
    addu    $s3,$s3,$t0
    addu    $s3,$s3,$s0
    move    $s2,$s0
.Lstep:
    beq     $s2,$s3,.Ltail
     nop
    lw      $t6,CBS_AGE($s2)
    lw      $t5,CBS_OP($s2)
    lw      $t2,CBS_ADDR($s2)
    lw      $t4,CBS_DATA($s2)
    addu    $t6,$t6,$s6
8:  mfc0    $t7,$9
    subu    $t7,$t7,$t6
    bltz    $t7,8b
     move   $v0,$zero
    mfc0    $a2,$13
    beqz    $t5,.Lwrite
     addiu  $t7,$t5,-CBS_LW
    beqz    $t7,.Lread
     mfc0   $t0,$9
    nop
    b       .Lsave
     mfc0   $t1,$9
.Lwrite:
    mfc0    $t0,$9
cbs_write:
    sw      $t4,0($t2)
    /* Preserve posting across the following load. The close stamp
       bounds CPU issue. The RSP tap measures downstream visibility. */
    b       .Lsave
     mfc0   $t1,$9
.Lread:
cbs_read:
    lw      $v0,0($t2)
    or      $v0,$v0,$zero
    mfc0    $t1,$9
.Lsave:
    mfc0    $a3,$13
    sw      $t0,CBS_OPEN($s2)
    sw      $t1,CBS_CLOSE($s2)
    sw      $v0,CBS_VALUE($s2)
    sw      $a2,CBS_CAUSE_BEFORE($s2)
    sw      $a3,CBS_CAUSE_AFTER($s2)
    b       .Lstep
     addiu  $s2,$s2,CBS_STEP_SIZE
.Ltail:
    addiu   $t7,$s6,2500
    move    $t4,$zero
9:  mfc0    $t0,$9
    mfc0    $t1,$13
    mfc0    $t2,$9
    andi    $t1,$t1,0x400
    bnez    $t1,10f
     subu   $t3,$t2,$t7
    bltz    $t3,9b
     move   $t4,$t0
    b       .Lreturn
     nop
10: sw      $t4,CBS_IRQ_LO($s0)
    sw      $t2,CBS_IRQ_HI($s0)
    ori     $t0,$zero,1
    sw      $t0,CBS_DONE($s0)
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
     addiu  $sp,$sp,64
    .balign 32
cbs_end:

    .section .rodata.cross_bus_rsp,"a",@progbits
    .balign 4
    .globl cbs_rsp,cbs_rsp_end,cbs_offer,cbs_tap,cbs_ops,cbs_taps,cbs_break
cbs_rsp:
    lw      $8,CBS_RSP_PRE($zero)
    lw      $9,CBS_RSP_POST($zero)
    lw      $10,CBS_RSP_ARG($zero)
11: addiu   $8,$8,-1
    bnez    $8,11b
     nop
cbs_offer:
    nop
12: addiu   $9,$9,-1
    bnez    $9,12b
     nop
cbs_tap:
    mfc0    $11,$9
    nop
    sw      $11,CBS_RSP_VALUE($zero)
cbs_break:
    break   0
     nop
cbs_rsp_end:
cbs_ops:
    nop
    mtc0    $10,$9
    mtc0    $10,$2
    mtc0    $10,$3
cbs_taps:
    mfc0    $11,$9
    lw      $11,CBS_LOCAL($zero)
    mfc0    $11,$6
    .set pop
