#include "si_direct_lw_history_layout.h"
#include "si_serial_phase.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.460.si_direct_lw_history,"a",@progbits
    .balign 32
    .globl dlh_image,dlh_end,dlh_lw

dlh_image:
    daddiu  $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $ra,64($sp)

    li      $s0,DLH_PIF
    li      $s1,DLH_RI
    li      $t0,DLH_CODE
    addiu   $t1,$t0,dlh_end-dlh_image
.Lwarm_code:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm_code
     nop
    move    $t0,$a0
    addiu   $t1,$t0,DLH_LIVE_BYTES
.Lwarm_data:
    lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,.Lwarm_data
     nop
    lw      $s4,DLH_PAYLOAD($a0)
    move    $s3,$zero
    move    $s5,$zero
    move    $s6,$zero

    /* The ring and the register file are the only live storage after
       warming. Keep RI enabled through the entire history search. */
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
    srl     $t1,$t1,4
    beq     $t1,$a2,.Lfound
     nop
    beq     $t1,$a3,.Lfound
     nop
.Lnext:
    addiu   $s6,$s6,1
    sltiu   $t0,$s6,DLH_LIMIT
    bnez    $t0,.Lguard
     nop
    li      $v0,DLH_NO_HISTORY
    b       .Lreturn
     addiu  $s6,$s6,-1

.Lfound:
    sw      $s6,DLH_STEPS($a0)
    sw      $t1,DLH_HISTORY($a0)
    /* Disable future refreshes only after the local reference. The
       scheduled opening leaves time for a refresh already in flight.
       Do not read RI during the five-read train. */
    lw      $s2,0($s1)
    sw      $s2,DLH_RI_BEFORE($a0)
    lui     $t0,DLH_RI_ENABLE>>16
    xor     $s7,$s2,$t0
    mfc0    $t0,$9
    sw      $s7,0($s1)
    sync
    lw      $t1,0($s1)
    sw      $t1,DLH_RI_PAUSED($a0)
    sw      $t0,DLH_PAUSE_START($a0)

    /* Select the requested DPC-relative LW phase without moving the
       offer into another PIF word. The word age is a multiple of
       three. Add the shortest forward gap to the requested residue. */
    lw      $t0,DLH_ORIGIN($a0)
    subu    $t1,$t5,$t4
    addiu   $t1,$t1,-1          /* reference Count half */
    subu    $t0,$t4,$t0
    sll     $t0,$t0,1
    addu    $t0,$t0,$t1
    li      $t2,3
    divu    $zero,$t0,$t2
    mfhi    $t0
    srl     $t2,$a1,16
    subu    $t0,$t2,$t0
    bgez    $t0,.Lphase_ready
     andi   $v0,$a1,0xffff
    addiu   $t0,$t0,3
.Lphase_ready:
    addu    $v0,$v0,$t0
    addu    $v0,$v0,$t1
    andi    $v1,$v0,1
    srl     $v0,$v0,1
    addu    $v0,$v0,$s3
    /* The call to the sampler takes two clocks after the gate. */
    addiu   $a2,$a0,DLH_VISITS
    bal     .Lgate
     addiu  $v0,$v0,-1
.Ltrain:
    bal     .Lread
     nop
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
dlh_lw:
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
    sw      $s2,0($s1)
    sync
    sw      $t0,DLH_PAUSE_END($a0)
    b       .Lreturn_registers
     nop
.Lpayload_error:
    b       .Lreturn
     li     $v0,DLH_PAYLOAD_ERROR
.Loff_grid:
    li      $v0,DLH_OFF_GRID
.Lreturn:
    sw      $s6,DLH_STEPS($a0)
    sw      $s5,DLH_HISTORY($a0)
.Lreturn_registers:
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
     daddiu $sp,$sp,80
    .balign 32
dlh_end:
    .set pop
