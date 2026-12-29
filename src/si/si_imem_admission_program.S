#include "si_imem_admission_layout.h"
#include "si_serial_phase.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.480.si_imem_admission,"a",@progbits
    .balign 32
    .globl ifa_image,ifa_image_end,ifa_dispatch

ifa_image:
    daddiu  $sp,$sp,-96
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $ra,64($sp)
    sd      $fp,72($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,80($sp)
    sw      $t1,84($sp)

    li      $s0,DLH_PIF
    li      $s1,DLH_RI
    li      $t0,IFA_CODE
    addiu   $t1,$t0,ifa_image_end-ifa_image
.Lwarm_code:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm_code
     nop
    move    $t0,$a0
    addiu   $t1,$t0,IFA_LIVE_BYTES
.Lwarm_data:
    lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,.Lwarm_data
     nop
    lw      $s4,DLH_PAYLOAD($a0)
    move    $s3,$zero
    move    $s5,$zero
    move    $s6,$zero

    /* Cache the dispatch/return and the cached worker regardless of
       which worker will be selected. Keep all live stamps in the
       separate, warmed record while looking for a known history. */
    li      $t0,IFA_DISPATCH
    cache   0x14,0($t0)
    cache   0x14,32($t0)
    cache   0x14,64($t0)
    cache   0x14,96($t0)         /* The return jump delay slot starts this line. */
    li      $t0,IFA_CACHED
    cache   0x14,0($t0)
    li      $t0,IFA_RETURN_PC
    cache   0x04,0($t0)
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,IFA_TAG_BEFORE($a0)
    mfc0    $s2,$9
    lw      $fp,0($s1)
.Lguard:
    bal     .Lread
     nop
    andi    $t0,$s6,DLH_GUARDS-1
    sll     $t0,$t0,4
    addu    $t0,$t0,$a0
    sw      $t4,DLH_GUARD_RING($t0)
    sw      $t5,DLH_GUARD_RING+4($t0)
    sw      $t6,DLH_GUARD_RING+8($t0)
    sw      $v0,DLH_GUARD_RING+12($t0)
    /* The guard reply is already in registers. A BANK read between
       guards bounds one transition when the bit differs. The long
       horizontal period exceeds a complete guard interval. */
    move    $t7,$s2
    move    $t8,$fp
    mfc0    $s2,$9
    lw      $fp,0($s1)
    mfc0    $t9,$9
    xor     $k0,$t8,$fp
    lui     $k1,DLH_RI_BANK>>16
    and     $k0,$k0,$k1
    bne     $v0,$s4,.Lpayload_error
     subu   $t0,$t4,$s3
    move    $s3,$t4
    beqz    $s6,.Lnext
     addiu  $t0,$t0,-(31*DLH_PERIOD/2-2)
    sltiu   $t1,$t0,5
    bnez    $t1,.Lmatch
     sll    $s5,$s5,1
    addiu   $t0,$t0,-DLH_PERIOD/2
    sltiu   $t1,$t0,5
    bnez    $t1,.Lblocked
     addiu  $t0,$t0,-DLH_PERIOD/2
    sltiu   $t1,$t0,5
    beqz    $t1,.Loff_grid
     nop
    sll     $s5,$s5,1
    ori     $s5,$s5,1
.Lblocked:
    sll     $s5,$s5,1
    ori     $s5,$s5,1
.Lmatch:
    sltiu   $t0,$s6,DLH_GUARDS-1
    bnez    $t0,.Lnext
     sll    $t1,$s5,4
    beqz    $k0,.Lnext
     nop
    srl     $t1,$t1,4
    beq     $t1,$a2,.Lfound
     nop
    beq     $t1,$a3,.Lfound
     nop
.Lnext:
    addiu   $s6,$s6,1
    sltiu   $t0,$s6,IFA_LIMIT
    bnez    $t0,.Lguard
     nop
    li      $v0,DLH_NO_HISTORY
    b       .Lreturn
     addiu  $s6,$s6,-1

.Lfound:
    sw      $s6,DLH_STEPS($a0)
    sw      $t1,DLH_HISTORY($a0)
    sw      $t7,IFA_BANK($a0)
    sw      $t8,IFA_BANK+4($a0)
    sw      $s2,IFA_BANK_NOW($a0)
    sw      $t9,IFA_BANK_NOW+4($a0)
    sw      $fp,IFA_BANK_NOW+8($a0)
    sw      $fp,DLH_RI_BEFORE($a0)
    /* Settle after the upper BANK stamp. Test the latest safe store
       against the earlier read before committing it. All instructions
       from the deadline check through SYNC are in warmed code. */
1:  mfc0    $t0,$9
    subu    $t1,$t0,$t9
    sltiu   $t1,$t1,IFA_BANK_SETTLE
    bnez    $t1,1b
     subu   $t1,$t0,$t7
    sltiu   $t1,$t1,IFA_BANK_DEADLINE
    beqz    $t1,.Lbank_error
     lui    $t2,DLH_RI_ENABLE>>16
    and     $t1,$fp,$t2
    beqz    $t1,.Lbank_error
     xor    $s7,$fp,$t2
    mfc0    $t0,$9
    sw      $s7,0($s1)
    sync
    mfc0    $t1,$9
    sw      $t0,DLH_PAUSE_START($a0)
    sw      $t1,IFA_STORE_CLOSE($a0)
    lw      $t0,0($s1)
    sw      $t0,DLH_RI_PAUSED($a0)

    /* Count advances every two CPU clocks (VR4300 UM §6.3.3).
       Take one-clock dispatch steps and retain the worker entry
       separately. t5 still holds the guard's second Count tap. */
    subu    $t1,$t5,$t4
    addiu   $t1,$t1,-1
    addu    $v0,$a1,$t1
    andi    $v1,$v0,1
    srl     $v0,$v0,1
    addu    $v0,$v0,$s3
    addiu   $v0,$v0,-1
    lw      $a1,IFA_WORKER($a0)
    move    $a2,$s4
    move    $s1,$s0             /* Original PFR1 worker's word register. */
    li      $s7,IFA_DISPATCH
    lui     $s5,IFA_CODE>>16
    ori     $s5,$s5,(IFA_CODE&0xffff)+(.Lfirst_return-ifa_image)
    bal     .Lgate
     nop
    jr      $s7
     nop
.Lfirst_return:
    sw      $t2,IFA_ENTRY($a0)
    sw      $t3,IFA_USE($a0)
    addiu   $a2,$a0,DLH_VISITS
    b       .Lsave_sample
     nop
.Ltrain:
    bal     .Lread
     nop
.Lsave_sample:
    sw      $t7,DLH_OPEN($a2)
    sw      $t8,DLH_OPEN+4($a2)
    sw      $t9,DLH_OPEN+8($a2)
    sw      $t4,DLH_CLOSE($a2)
    sw      $t5,DLH_CLOSE+4($a2)
    sw      $t6,DLH_CLOSE+8($a2)
    sw      $v0,DLH_DATA($a2)
    addiu   $a2,$a2,DLH_VISIT_BYTES
    addiu   $t0,$a0,DLH_LIVE_BYTES
    bne     $a2,$t0,.Ltrain
     nop
    b       .Lrestore
     move   $v0,$zero

    .balign 32
.Lread:
    /* SPP1 late-read opening, immediate payload dependency and close. */
    si_count_taps $t7,$t8,$t9
    lw      $v0,0($s0)
    or      $v0,$v0,$zero
    si_count_taps $t4,$t5,$t6
    jr      $ra
     nop

.Lgate:
    si_gate_count .Llate
.Llate:
    li      $v0,DLH_LATE_GATE
.Lrestore:
    mfc0    $t0,$9
    li      $s1,DLH_RI
    lw      $t1,0($s1)
    lui     $t2,DLH_RI_ENABLE>>16
    or      $t1,$t1,$t2
    sw      $t1,0($s1)
    sync
    sw      $t0,DLH_PAUSE_END($a0)
    li      $t0,IFA_RETURN_PC
    cache   0x04,0($t0)
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,IFA_TAG_AFTER($a0)
    b       .Lreturn_registers
     nop
.Lbank_error:
    b       .Lreturn
     li     $v0,IFA_BANK_ERROR
.Lpayload_error:
    b       .Lreturn
     li     $v0,DLH_PAYLOAD_ERROR
.Loff_grid:
    li      $v0,DLH_OFF_GRID
.Lreturn:
    sw      $s6,DLH_STEPS($a0)
    sw      $s5,DLH_HISTORY($a0)
.Lreturn_registers:
    lw      $t0,80($sp)
    lw      $t1,84($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $fp,72($sp)
    ld      $ra,64($sp)
    ld      $s7,56($sp)
    ld      $s6,48($sp)
    ld      $s5,40($sp)
    ld      $s4,32($sp)
    ld      $s3,24($sp)
    ld      $s2,16($sp)
    ld      $s1,8($sp)
    ld      $s0,0($sp)
    jr      $ra
     daddiu $sp,$sp,96
    .balign 32
ifa_image_end:

    .balign 32
ifa_dispatch:
    si_count_taps $t7,$t8,$t9
    .org ifa_dispatch + IFA_RETURN_PC - IFA_DISPATCH - 8
    jalr    $a1
     nop
.Lworker_return:
    si_count_taps $t4,$t5,$t6
    jr      $s5
     nop
    .org ifa_dispatch+0x80
    .set pop
