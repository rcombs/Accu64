#include "rdp_terminal_burst_layout.h"
#include "rdp_cache_pressure_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.86.terminal_burst_image,"a",@progbits
    .balign 32
    .globl accu_terminal_burst_image
accu_terminal_burst_image:
    addiu   $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    sd      $fp,72($sp)
    move    $s0,$a0
    bgezal  $zero,1f
     nop
1:  addiu   $t0,$ra,.Lwarm-1b
    addiu   $t1,$ra,.Lreturn_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    sltu    $t2,$t0,$t1
    bnez    $t2,2b
     nop

    .balign 32
.Lwarm:
    move    $t0,$s0
    addiu   $t1,$s0,TB_TRACE_BYTES
1:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    sltu    $t2,$t0,$t1
    bnez    $t2,1b
     nop

    lui     $s1,0xa440
    lui     $s2,0xa410
    lw      $s3,TB_PORT($s0)
    lw      $s4,TB_MASK($s0)
    lw      $s5,TB_TARGET($s0)
    addiu   $s6,$s0,TB_TRACE
    mfc0    $a0,$9
    lw      $t2,16($s1)
    move    $t9,$a0
    ori     $t6,$zero,PRESS_BEAM-2
    ori     $t7,$zero,PRESS_BEAM
    li      $t8,TB_LIMIT
.Lline:
    mfc0    $t0,$9
    lw      $t3,16($s1)
    mfc0    $t1,$9
    andi    $t4,$t2,0x3fe
    xor     $t4,$t4,$t6
    andi    $t5,$t3,0x3fe
    xor     $t5,$t5,$t7
    or      $t4,$t4,$t5
    beqz    $t4,.Loffer
     subu   $t4,$t1,$a0
    sltu    $t4,$t4,$t8
    beqz    $t4,.Lreturn
     move   $t2,$t3
    b       .Lline
     move   $t9,$t0

.Loffer:
    sw      $t2,TB_PREVIOUS($s0)
    sw      $t3,TB_BEAM($s0)
    sw      $t9,TB_EDGE_LO($s0)
    sw      $t1,TB_EDGE_HI($s0)
    addiu   $a0,$t1,PRESS_LAUNCH
    lw      $t2,TB_START($s0)
    lw      $t3,TB_END($s0)
    sw      $t2,0($s2)
    sync
1:  mfc0    $t0,$9
    subu    $t1,$t0,$a0
    bltz    $t1,1b
     nop
    mfc0    $t0,$9
    sw      $t3,4($s2)
    sync
    mfc0    $t1,$9
    sw      $t0,TB_OFFER_LO($s0)
    sw      $t1,TB_OFFER_HI($s0)
    addu    $fp,$t1,$t8
    addiu   $a0,$t1,TB_STEP
    move    $a1,$zero
    move    $a2,$zero
    move    $a3,$zero
    move    $s1,$zero
    move    $s7,$zero
    move    $t8,$zero
    move    $t9,$zero
    move    $v0,$zero
    move    $v1,$zero

    .balign 32
.Lpoll:
    mfc0    $t0,$9
    subu    $t1,$t0,$a0
    bltz    $t1,.Lpoll
     nop
    mfc0    $t1,$9
    lw      $t3,0($s3)
    mfc0    $t2,$9
    move    $t6,$zero
    srl     $t5,$s4,16
    beqz    $t5,.Lstatus_sampled
     nop
    lw      $t6,12($s2)
.Lstatus_sampled:
    mfc0    $t7,$9
    and     $t4,$t3,$s4
    beqz    $v0,.Lrecord
     addiu  $v0,$v0,1
    xor     $t5,$t3,$a3
    and     $t5,$t5,$s4
    beqz    $t5,.Lsteady
     nop
.Lrecord:
    /* Keep the last sample of the old plateau and first of the new.
       A steady plateau produces no stores in the polling loop. */
    sw      $a1,0($s6)
    sw      $a2,4($s6)
    sw      $a3,8($s6)
    sw      $t8,12($s6)
    sw      $t1,16($s6)
    sw      $t2,20($s6)
    sw      $t3,24($s6)
    sw      $t6,28($s6)
    sw      $t7,32($s6)
    sw      $a0,36($s6)
    sw      $t9,40($s6)
    sw      $s7,44($s6)
    sw      $s1,48($s6)
    addiu   $s6,$s6,TB_EVENT_BYTES
    addiu   $v1,$v1,1
    beq     $t4,$s5,.Lfinish
     sltiu  $t5,$v1,TB_EVENTS
    beqz    $t5,.Lfinish
     nop
    move    $s7,$t6
    b       .Lnext
     move   $s1,$t6
.Lsteady:
    or      $s7,$s7,$t6
    and     $s1,$s1,$t6
.Lnext:
    move    $a1,$t1
    move    $a2,$t2
    move    $a3,$t3
    move    $t8,$t6
    move    $t9,$t7
    subu    $t5,$t2,$fp
    bltz    $t5,.Lpoll
     addiu  $a0,$a0,TB_STEP

.Lfinish:
    lui     $s1,0xa440
    mfc0    $t0,$9
    lw      $t1,16($s1)
    mfc0    $t2,$9
    sw      $t0,TB_BEAM_END($s0)
    sw      $t1,TB_BEAM_END+4($s0)
    sw      $t2,TB_BEAM_END+8($s0)
    lw      $t0,4($s2)
    lw      $t1,12($s2)
    mfc0    $t2,$9
    sw      $t0,TB_FINAL($s0)
    sw      $t1,TB_FINAL+4($s0)
    sw      $t2,TB_FINAL+8($s0)
    sw      $v0,TB_POLLS($s0)
    sw      $v1,TB_USED($s0)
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
    ld      $fp,72($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32
.Lreturn_end:
    .space TB_CODE_BYTES-(.-accu_terminal_burst_image)
    .size accu_terminal_burst_image,.-accu_terminal_burst_image
    .set pop
