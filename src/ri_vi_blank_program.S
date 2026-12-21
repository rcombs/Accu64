#include "ri_vi_blank_layout.h"

    .section .rodata.ri_vi_blank,"a",@progbits
    .balign 32
    .set push
    .set noreorder
    .set noat
    .globl rvb_sampler
rvb_sampler:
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
    lui     $s1,0xa440
    lui     $s2,0xa470
    lw      $t8,RVB_START($s0)
    lw      $s3,RVB_ANCHOR($s0)
    lw      $s4,RVB_BLANK_GATE($s0)
    lw      $s5,RVB_ENABLE_GATE($s0)
    lw      $s7,RVB_BLANK_CONTROL($s0)
    addiu   $t4,$s0,RVB_EVENTS
    addiu   $t5,$t4,RVB_MAX_EVENTS*16
    move    $t6,$zero
    li      $t7,RVB_ACTIVE
    addiu   $t0,$a1,RVB_CODE_BYTES
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t0,1b
     nop
    sync
    mfc0    $s6,$9
    li      $t0,RVB_ALIGN_TIMEOUT
    addu    $s6,$s6,$t0

/* Count increments once per two CPU clocks (VR4300 manual §6.3.3).
   For a changed value, record the preceding read's opening Count and
   the changed read's closing Count. Include event stores in the next
   bracket instead of assuming a constant polling cadence. */
    .macro event kind, value, lo, hi
    beq     $t4,$t5,.Lfinish
     li     $t8,\kind
    sw      $t8,0($t4)
    sw      \value,4($t4)
    sw      \lo,8($t4)
    sw      \hi,12($t4)
    addiu   $t4,$t4,16
    .endm
.Lalign:
    mfc0    $a3,$9
    lw      $a1,16($s1)
    mfc0    $t2,$9
    andi    $t3,$a1,0x3fe
    beq     $t3,$t8,.Lstart
     subu   $t3,$t2,$s6
    bltz    $t3,.Lalign
     nop
    b       .Lfinish
     nop
.Lstart:
    event   RVB_VI_INITIAL,$a1,$a3,$t2
    mfc0    $a2,$9
    lw      $a0,16($s2)
    mfc0    $t2,$9
    event   RVB_RI_INITIAL,$a0,$a2,$t2

.Lpoll:
    mfc0    $t0,$9
    subu    $t3,$t0,$s6
    bgez    $t3,.Lfinish
     nop
    addiu   $t3,$t6,-1
    bnez    $t3,.Lmaybe_enable
     subu   $t3,$t0,$s4
    bgez    $t3,.Lblank
     nop
    b       .Lread
     nop
.Lmaybe_enable:
    addiu   $t3,$t6,-2
    bnez    $t3,.Lread
     subu   $t3,$t0,$s5
    bgez    $t3,.Lenable
     nop
.Lread:
    mfc0    $t0,$9
    lw      $t1,16($s2)
    mfc0    $t2,$9
    xor     $t3,$t1,$a0
    srl     $t3,$t3,16
    andi    $t3,$t3,1
    beqz    $t3,.Lread_vi
     nop
    event   RVB_RI_EDGE,$t1,$a2,$t2
.Lread_vi:
    move    $a0,$t1
    move    $a2,$t0
    mfc0    $t0,$9
    lw      $t1,16($s1)
    mfc0    $t2,$9
    beq     $t1,$a1,.Lnext
     nop
    event   RVB_VI_EDGE,$t1,$a3,$t2
    bnez    $t6,.Lnext
     andi   $t3,$t1,0x3fe
    bne     $t3,$s3,.Lnext
     nop
    addiu   $t6,$zero,1
    addu    $s4,$s4,$t2
    addu    $s5,$s5,$t2
    addiu   $s6,$t2,RVB_SPAN
.Lnext:
    move    $a1,$t1
    b       .Lpoll
     move   $a3,$t0

.Lblank:
    mfc0    $t0,$9
    sw      $s7,0($s1)
    sync
    mfc0    $t2,$9
    event   RVB_BLANK_STORE,$s7,$t0,$t2
    lw      $t3,0($s1)
    sw      $t3,RVB_BLANK_ECHO($s0)
    addiu   $t6,$zero,2
    b       .Lread
     nop
.Lenable:
    mfc0    $t0,$9
    sw      $t7,0($s1)
    sync
    mfc0    $t2,$9
    event   RVB_ENABLE_STORE,$t7,$t0,$t2
    lw      $t3,0($s1)
    sw      $t3,RVB_ENABLE_ECHO($s0)
    addiu   $t6,$zero,3
    b       .Lread
     nop

.Lfinish:
    /* Re-enable even on a timeout or a full trace. C checks the stage
       and then the per-visit prefix and suffix before publishing. */
    sw      $t7,0($s1)
    sync
    subu    $t4,$t4,$s0
    addiu   $t4,$t4,-RVB_EVENTS
    srl     $t4,$t4,4
    sw      $t4,RVB_USED($s0)
    sw      $t6,RVB_STAGE($s0)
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
    .org rvb_sampler+RVB_CODE_BYTES
    .set pop
