#include "dbus_reply_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.dbus_reply_cpu,"a",@progbits
    .balign 32
    .globl dbr_code, dbr_end, dbr_access, dbr_read, dbr_early, dbr_near, dbr_post, dbr_write, dbr_target_base

    /* Three cached MFC0s resolve the Count half at each endpoint.
       VR4300 UM §6.3.3 defines Count at half PClock. */
    .macro stamp x,y,z
    mfc0    \x,$9
    nop
    nop
    mfc0    \y,$9
    nop
    nop
    nop
    nop
    mfc0    \z,$9
    .endm
    .macro record at,x,y,z
    sw      \x,\at($s0)
    sw      \y,\at+4($s0)
    sw      \z,\at+8($s0)
    .endm

dbr_code:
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
    lw      $s1,DBR_ORIGIN($s0)
    lw      $s2,DBR_TARGET($s0)
    lw      $s3,DBR_TAG($s0)
    lw      $s4,DBR_RELEASE($s0)
    li      $s5,DBR_CODE
    addiu   $t1,$s5,dbr_end-dbr_code
    move    $t0,$s5
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    move    $t0,$s0
    addiu   $t1,$s0,DBR_BYTES
2:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    sltu    $t2,$t0,$t1
    bnez    $t2,2b
     nop
    sync
    sru_refresh_poll
    beqz    $v1,.Lexit
     move   $s6,$t7
    sw      $v0,DBR_EDGE($s0)
    sw      $s6,DBR_EDGE+4($s0)
    lw      $t0,16($t9)
    sw      $t0,DBR_BANK($s0)
3:  mfc0    $t0,$9
    subu    $t0,$t0,$s6
    sltiu   $t0,$t0,DBR_BANK_SETTLE
    bnez    $t0,3b
     nop

    /* Last RDRAM access before any DMA. All subsequent ledger writes
       use the warmed D-cache lines. */
    lw      $t3,DBR_PTR($s0)
    mfc0    $t0,$9
    lw      $t1,0($t3)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    record  DBR_PRIME,$t0,$t2,$t1

    /* Pin the SP release phase separately from the CPU issue phase,
       so a different primer row does not move the release residue. */
    lw      $a3,DBR_PHASE($s0)
    addiu   $t9,$s5,.Lrelease_runway-dbr_code+20
    accu_count_phase_jump $s1
.Lrelease_runway:
    .rept 5
    nop
    .endr
    b       .Lrelease
     lui    $a1,0xa404
.Lrelease:
    stamp   $t3,$t4,$t0
    sw      $s4,16($a1)
    sync
    mfc0    $t1,$9
    record  DBR_RELEASE_TAPS,$t3,$t4,$t0
    sw      $t0,DBR_LAUNCH($s0)
    sw      $t1,DBR_LAUNCH+4($s0)
    lw      $t2,DBR_CAL($s0)
    bnez    $t2,.Lcalibration
     move   $s7,$t1
    lw      $t2,DBR_DELAY($s0)
    addu    $t2,$t2,$t0
4:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,4b
     nop
dbr_target_base:
    lui     $a1,0xa400
    lw      $a3,DBR_PHASE($s0)
    addiu   $t9,$s5,.Lrunway-dbr_code+20
    accu_count_phase_jump $s1
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Laccess
     nop
.Laccess:
    stamp   $t0,$t1,$t2
dbr_early:
    nop
    mfc0    $t3,$9
    .rept 18
    nop
    .endr
    mfc0    $t4,$9
dbr_near:
    nop
    mfc0    $t5,$9
    mfc0    $t9,$13
    stamp   $s6,$s7,$k0
dbr_access:
    or      $v0,$zero,$zero
    or      $v0,$v0,$zero
    stamp   $t6,$t7,$t8
    mfc0    $a3,$13
    mfc0    $a2,$9
dbr_post:
    nop
    mfc0    $k1,$9

    record  DBR_GATE,$t0,$t1,$t2
    sw      $t3,DBR_EARLY_HI($s0)
    sw      $t4,DBR_NEAR($s0)
    sw      $t5,DBR_NEAR+4($s0)
    record  DBR_OPEN,$s6,$s7,$k0
    record  DBR_CLOSE,$t6,$t7,$t8
    sw      $a2,DBR_POST($s0)
    sw      $k1,DBR_POST+4($s0)
    sw      $t9,DBR_CAUSE($s0)
    sw      $a3,DBR_CAUSE+4($s0)
    sw      $v0,DBR_VALUE($s0)

    /* The two Cause reads bracket the sticky BREAK observation.
       A late poll cannot assign a point inside the CPU read. */
    beqz    $s4,.Ldone
     andi   $t0,$a3,0x400
    beqz    $t0,.Lpoll_start
     andi   $t0,$t9,0x400
    move    $t1,$a2
    beqz    $t0,.Lrecord_irq
     move   $t0,$t5
    lw      $t0,DBR_LAUNCH($s0)
    b       .Lrecord_irq
     move   $t1,$s6
.Lpoll_start:
    b       .Lpoll
     move   $t2,$t6
.Lcalibration:
    move    $t2,$s7
.Lpoll:
    lw      $t3,DBR_LAUNCH($s0)
5:  mfc0    $t0,$9
    mfc0    $t1,$13
    mfc0    $t4,$9
    andi    $t1,$t1,0x400
    bnez    $t1,6f
     subu   $t5,$t4,$t3
    sltiu   $t5,$t5,DBR_TIMEOUT
    bnez    $t5,5b
     move   $t2,$t0
    b       .Lexit
     nop
6:  move    $t0,$t2
    move    $t1,$t4
.Lrecord_irq:
    sw      $t0,DBR_IRQ($s0)
    sw      $t1,DBR_IRQ+4($s0)
.Ldone:
    ori     $t0,$zero,1
    sw      $t0,DBR_DONE($s0)
.Lexit:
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
    .balign 32,0
dbr_end:
dbr_read:
    lw      $v0,0($s2)
dbr_write:
    sw      $s3,DBR_CPU_TAG($a1)

    .section .rodata.dbus_reply_rsp,"a",@progbits
    .balign 4
    .globl dbr_rsp, dbr_rsp_end, dbr_offer, dbr_observe, dbr_in, dbr_out, dbr_local_sample, dbr_busy_sample
dbr_rsp:
    /* RSP scalar rate is 3/4 Count per issued slot on NTSC.
       Fixed loops and a single observation per visit. */
    lw      $8,DBR_RSP_PRE($zero)
    lw      $9,DBR_RSP_POST($zero)
    ori     $10,$zero,7
1:  addiu   $8,$8,-1
    bnez    $8,1b
     nop
dbr_offer:
    nop
2:  addiu   $9,$9,-1
    bnez    $9,2b
     nop
dbr_observe:
    lw      $11,DBR_CPU_TAG($zero)
    sw      $11,DBR_RESULT($zero)
    break   0
     nop
dbr_rsp_end:
dbr_in:
    mtc0    $10,$2
dbr_out:
    mtc0    $10,$3
dbr_local_sample:
    lw      $11,DBR_DMA_LOCAL($zero)
dbr_busy_sample:
    mfc0    $11,$6

    .set pop
