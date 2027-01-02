#include "ri_vertical_strobe_layout.h"
#include "cpu/count_phase_gate.inc"

    .section .rodata.ri_vertical_strobe,"a",@progbits
    .balign 32
    .set push
    .set noreorder
    .set noat
    .globl rvs_image,rvs_first,rvs_second,rvs_ri,rvs_ram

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

    .macro observe port,offset,base=$s0
    mfc0    $t0,$9
    lw      $t1,16(\port)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    save    \base,\offset,$t0,$t1,$t2
    .endm

    .macro edge offset
    bal     .Lbank_edge
     addiu  $a2,$s0,\offset
    .endm

    /* VR4300 UM §6.3.3. Keep both Count halves around the
       issue and dependent consumer, and use one patched LW slot. */
    .macro timed op,offset
    move    $v0,$zero
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    .rept 4
    nop
    .endr
    mfc0    $t2,$9
\op:
    nop
    or      $v0,$v0,$zero
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    sw      $t0,\offset($s0)
    sw      $t1,\offset+4($s0)
    sw      $t2,\offset+8($s0)
    sw      $t3,\offset+12($s0)
    sw      $t4,\offset+16($s0)
    sw      $t5,\offset+20($s0)
    sw      $v0,\offset+24($s0)
    .endm

rvs_image:
    move    $t0,$sp
    addiu   $sp,$a0,RVS_STACK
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
    li      $s7,RVS_DATA
    lw      $t0,RVS_CUT($s0)
    sll     $t0,$t0,2
    addiu   $s5,$a1,.Lrunway_end-rvs_image-4*144
    subu    $s5,$s5,$t0
    lw      $s6,RVS_GAP($s0)
    addiu   $t9,$a1,RVS_CODE_BYTES
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t9,1b
     nop
    sync

    /* CURRENT identifies the line entering the compare aperture.
       Only the masked VI Cause indication is polled at the edge. */
    lw      $t6,RVS_LINE($s0)
    addiu   $t6,$t6,-2
    mfc0    $t7,$9
    li      $t8,1650000
    addu    $t7,$t7,$t8
.Lbeam:
    mfc0    $t0,$9
    lw      $t1,16($s2)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    beq     $t1,$t6,.Lpreceding
     subu   $t8,$t2,$t7
    bltz    $t8,.Lbeam
     nop
    b       .Lfinish
     nop
.Lpreceding:
    save    $s0,RVS_BEAM_BEFORE,$t0,$t1,$t2
    addiu   $t7,$t2,2*RVS_PERIOD
    mfc0    $t0,$9
    mfc0    $t1,$13
    andi    $t1,$t1,0x400
    bnez    $t1,.Lfinish
     nop
.Lcompare:
    mfc0    $t2,$9
    mfc0    $t1,$13
    andi    $t1,$t1,0x400
    bnez    $t1,.Lselected
     subu   $t8,$t2,$t7
    bltz    $t8,.Lcompare
     move   $t0,$t2
    b       .Lfinish
     nop
.Lselected:
    mfc0    $t2,$9
    sw      $t0,RVS_COMPARE($s0)
    sw      $t2,RVS_COMPARE+4($s0)
    subu    $t2,$t2,$t0
    srl     $t2,$t2,1
    addu    $s3,$t0,$t2
    addiu   $s3,$s3,RVS_PERIOD
    edge    RVS_PRE
    lw      $t2,RVS_BANK($s0)
    lui     $t3,1
    and     $t3,$t1,$t3
    beq     $t2,$t3,2f
     nop
    addiu   $s3,$s3,RVS_PERIOD
    edge    RVS_PRE
2:  addiu   $s3,$s3,RVS_PERIOD
    edge    RVS_PRE+24
    addiu   $s3,$s3,RVS_PERIOD
    edge    RVS_PRE+48
    addiu   $s4,$s3,RVS_PERIOD
    sw      $s4,RVS_TARGET($s0)

    addiu   $t3,$s4,-384
    wait_count $t3,$t0
    lw      $t1,0($s7)
    or      $t1,$t1,$zero
    sw      $t1,RVS_PRIME($s0)
    addiu   $t3,$s4,-256
    wait_count $t3,$t0
    observe $s1,RVS_BEFORE

    /* Keep the Count deadline at a fixed half-cycle relative to
       the compare projection. The runway moves the tested LW by
       one CPU clock per cut without adding any bus traffic. */
    addiu   $t8,$s4,-82
    move    $a3,$zero
    bal     3f
     nop
3:  addiu   $t9,$ra,.Lphase_end-3b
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
    .rept 288
    nop
    .endr
.Lrunway_end:
    timed rvs_first,RVS_FIRST

    /* The two-read arm issues the second load one polling iteration
       later. The RAM control uses an earlier independent deadline. */
    addu    $t8,$t2,$s6
    wait_count $t8,$t7
    timed rvs_second,RVS_SECOND

    addiu   $t3,$s4,256
    wait_count $t3,$t0
    observe $s1,RVS_AFTER
    addiu   $t3,$s4,RVS_PERIOD/2
    wait_count $t3,$t0
    observe $s1,RVS_MID
    observe $s2,RVS_BEAM_AFTER
    addiu   $s3,$s4,RVS_PERIOD
    edge    RVS_POST
    addiu   $s3,$s3,RVS_PERIOD
    edge    RVS_POST+24
    ori     $t0,$zero,1
    sw      $t0,RVS_COMPLETE($s0)

.Lfinish:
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

.Lbank_edge:
    addiu   $t3,$s3,-64
    wait_count $t3,$t0
    observe $s1,0,$a2
    addiu   $t3,$s3,64
    wait_count $t3,$t0
    observe $s1,12,$a2
    jr      $ra
     nop

    .org rvs_image+RVS_CODE_BYTES
rvs_ri:
    lw      $v0,16($s1)
rvs_ram:
    lw      $v0,0($s7)
    .set pop
