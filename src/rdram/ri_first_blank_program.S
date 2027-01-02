#include "ri_first_blank_layout.h"
#include "ri_vi_blank_layout.h"
#include "cpu/count_phase_gate.inc"

    .section .rodata.ri_first_blank,"a",@progbits
    .balign 32
    .set push
    .set noreorder
    .set noat
    .globl rfp_image,rfp_probe1,rfp_probe2,rfp_probe3,rfp_prefix,rfp_prefix_ri,rfp_prefix_vi,rfp_ops

    .macro wait_count deadline,temp
1:  mfc0    \temp,$9
    subu    \temp,\temp,\deadline
    bltz    \temp,1b
     nop
    .endm

    .macro save base,offset,lo,value,hi
    sw      \lo,\offset(\base)
    sw      \value,\offset+4(\base)
    sw      \hi,\offset+8(\base)
    .endm

    .macro observe port, offset
    mfc0    $t0,$9
    lw      $t1,16(\port)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    save    $s0,\offset,$t0,$t1,$t2
    .endm

    .macro edge offset
    bal     .Ledge
     addiu  $a2,$s0,\offset
    .endm

rfp_image:
    move    $t0,$sp
    addiu   $sp,$a0,RFP_STACK
    sd      $t0,0($sp)
    sd      $ra,8($sp)
    sd      $s0,16($sp)
    sd      $s1,24($sp)
    sd      $s2,32($sp)
    sd      $s3,40($sp)
    sd      $s4,48($sp)
    sd      $s5,56($sp)
    sd      $s6,64($sp)
    sd      $s7,72($sp)
    move    $s0,$a0
    lui     $s1,0xa470
    lui     $s2,0xa440
    li      $s6,RVB_ACTIVE
    lw      $t0,RFP_CUT($s0)
    sll     $t0,$t0,2
    addiu   $s5,$a1,.Lrunway_end-rfp_image-4*144
    subu    $s5,$s5,$t0
    addiu   $t9,$a1,RFP_CODE_BYTES
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t9,1b
     nop
    sync

    /* Select an ordinary line of RVB1's empty raster. Preserve the
       previous and changed VI samples' Count aperture. */
    mfc0    $t6,$9
    li      $t7,RVB_ALIGN_TIMEOUT
    addu    $t6,$t6,$t7
.Lordinary:
    mfc0    $a0,$9
    lw      $a1,16($s2)
    andi    $t1,$a1,0x3fe
    addiu   $t1,$t1,-16
    sltiu   $t1,$t1,448
    bnez    $t1,.Lline
     subu   $t1,$a0,$t6
    bltz    $t1,.Lordinary
     nop
    b       .Lfinish
     nop
.Lline:
    mfc0    $t0,$9
    lw      $t1,16($s2)
    mfc0    $t2,$9
    xor     $t3,$t1,$a1
    andi    $t3,$t3,0x3fe
    bnez    $t3,.Lselected
     subu   $t3,$t2,$t6
    move    $a0,$t0
    bltz    $t3,.Lline
     move   $a1,$t1
    b       .Lfinish
     nop
.Lselected:
    save    $s0,RFP_BEAM,$a0,$t1,$t2
    subu    $t2,$t2,$a0
    srl     $t2,$t2,1
    addu    $s3,$a0,$t2
    addiu   $s3,$s3,RFP_PERIOD
    edge    RFP_PRE
    lw      $t2,RFP_BANK($s0)
    lui     $t3,1
    and     $t3,$t1,$t3
    beq     $t2,$t3,2f
     nop
    addiu   $s3,$s3,RFP_PERIOD
    edge    RFP_PRE
2:  addiu   $s3,$s3,RFP_PERIOD
    edge    RFP_PRE+24
    addiu   $s3,$s3,RFP_PERIOD
    edge    RFP_PRE+48
    addiu   $s4,$s3,RFP_PERIOD
    lw      $t6,RFP_MODE($s0)
    addiu   $t1,$t6,-RFP_STOPPED
    bnez    $t1,3f
     andi   $t2,$t6,1
    addiu   $s4,$s4,3*RFP_PERIOD
3:  addiu   $s7,$s3,RFP_PERIOD-RFP_LATE_LEAD
    bnez    $t2,4f
     nop
    beqz    $t1,4f
     nop
    addiu   $s7,$s3,RFP_PERIOD-RFP_EARLY_LEAD
4:  sw      $s4,RFP_TARGET($s0)
    sw      $s7,RFP_GATE($s0)

    /* Fixed-length RVB RI/VI poll prefix, or two VI reads in each
       matching pair. These are distant from both neighboring edges. */
    addiu   $t3,$s7,-600
    wait_count $t3,$t0
    ori     $t6,$zero,8
    move    $a3,$zero
.Lprefix:
    mfc0    $t0,$9
rfp_prefix:
    lw      $t1,16($s2)
    lw      $t4,16($s2)
    or      $t4,$t4,$zero
    mfc0    $t2,$9
    bnez    $a3,5f
     addiu  $t6,$t6,-1
    save    $s0,RFP_PREFIX,$t0,$t1,$t2
5:  bnez    $t6,.Lprefix
     ori    $a3,$zero,1
    save    $s0,RFP_PREFIX+12,$t0,$t1,$t2

    lw      $t7,RFP_CONTROL($s0)
    wait_count $s7,$t0
    mfc0    $t0,$9
    sw      $t7,0($s2)
    sync
    lw      $t1,0($s2)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    save    $s0,RFP_BLANK,$t0,$t1,$t2
    lw      $t6,RFP_MODE($s0)
    addiu   $t6,$t6,-RFP_STOPPED
    bnez    $t6,.Lbefore
     nop
    addiu   $t3,$s4,-3*RFP_PERIOD+256
    wait_count $t3,$t0
    observe $s1,RFP_BRIDGE
    addiu   $t3,$s4,-2*RFP_PERIOD+256
    wait_count $t3,$t0
    observe $s1,RFP_BRIDGE+12
    addiu   $t3,$s4,-RFP_PERIOD+256
    wait_count $t3,$t0
    observe $s1,RFP_BRIDGE+24
.Lbefore:
    addiu   $t3,$s4,-256
    wait_count $t3,$t0
    observe $s1,RFP_BEFORE

    /* Tie the phase and the six-clock wait loop to the projected
       BANK center. Jump into one of the warm NOP slots to sweep
       the actual opening at single-CPU-clock spacing. */
    addiu   $t8,$s4,-82
    move    $a3,$zero
    bal     6f
     nop
6:  addiu   $t9,$ra,.Lphase_end-6b
    accu_count_phase_jump $s4
    .rept 5
    nop
    .endr
.Lphase_end:
    b       .Ldeadline
     nop
.Ldeadline:
    mfc0    $t0,$9
    nop
    subu    $t0,$t0,$t8
    nop
    bltz    $t0,.Ldeadline
     nop
    jr      $s5
     nop
    .rept 240
    nop
    .endr
.Lrunway_end:
    move    $a2,$zero
    move    $v0,$zero
    move    $v1,$zero
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    mfc0    $t3,$9
rfp_probe1:
    nop
    or      $a2,$a2,$zero
    mfc0    $t4,$9
    mfc0    $t5,$9
rfp_probe2:
    nop
    or      $v0,$v0,$zero
    mfc0    $t6,$9
    mfc0    $t7,$9
rfp_probe3:
    nop
    or      $v1,$v1,$zero
    mfc0    $t8,$9
    mfc0    $t9,$9
    nop
    nop
    mfc0    $k0,$9
    nop
    nop
    mfc0    $k1,$9
    save    $s0,RFP_SHOTS,$t3,$a2,$t4
    save    $s0,RFP_SHOTS+12,$t5,$v0,$t6
    save    $s0,RFP_SHOTS+24,$t7,$v1,$t8
    save    $s0,RFP_STAMPS,$t0,$t1,$t2
    save    $s0,RFP_STAMPS+12,$t9,$k0,$k1

    addiu   $t3,$s4,256
    wait_count $t3,$t0
    observe $s1,RFP_AFTER
    addiu   $t3,$s4,RFP_PERIOD/2
    wait_count $t3,$t0
    observe $s1,RFP_MID
    addiu   $s3,$s4,RFP_PERIOD
    edge    RFP_POST
    addiu   $s3,$s3,RFP_PERIOD
    edge    RFP_POST+24
    observe $s2,RFP_BEAM_AFTER
    ori     $t0,$zero,1
    sw      $t0,RFP_COMPLETE($s0)
.Lfinish:
    sw      $s6,0($s2)
    sync
    lw      $t0,0($s2)
    ld      $t0,0($sp)
    ld      $ra,8($sp)
    ld      $s0,16($sp)
    ld      $s1,24($sp)
    ld      $s2,32($sp)
    ld      $s3,40($sp)
    ld      $s4,48($sp)
    ld      $s5,56($sp)
    ld      $s6,64($sp)
    ld      $s7,72($sp)
    jr      $ra
     move   $sp,$t0

.Ledge:
    addiu   $t3,$s3,-64
    wait_count $t3,$t0
    mfc0    $t0,$9
    lw      $t1,16($s1)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    save    $a2,0,$t0,$t1,$t2
    addiu   $t3,$s3,64
    wait_count $t3,$t0
    mfc0    $t0,$9
    lw      $t1,16($s1)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    sw      $t0,12($a2)
    sw      $t1,16($a2)
    jr      $ra
     sw     $t2,20($a2)
    .org rfp_image+RFP_CODE_BYTES

rfp_prefix_ri:
    lw      $t1,16($s1)
rfp_prefix_vi:
    lw      $t1,16($s2)
rfp_ops:
    lw      $a2,16($s1)
    lw      $a2,16($s2)
    lw      $v0,16($s1)
    lw      $v0,16($s2)
    lw      $v1,16($s1)
    lw      $v1,16($s2)
    .set pop
