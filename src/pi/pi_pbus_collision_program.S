#include "pi_pbus_collision_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.pi_pbus_collision,"a",@progbits
    .balign 32
    .globl pbc_start,pbc_end,pbc_source,pbc_offer,pbc_read,pbc_status,pbc_terminal
    .globl pbc_offer_gate,pbc_probe_gate,pbc_dense_offer,pbc_dense_probe

    /* VR4300 User's Manual §6.3.3. The Count triplet resolves
       half PClock at the opening and dependent use. */
    .macro stamp a,b,c
    mfc0    \a,$9
    nop
    nop
    mfc0    \b,$9
    nop
    nop
    nop
    nop
    mfc0    \c,$9
    .endm
    .macro record field,a,b,c
    sw      \a,\field($s0)
    sw      \b,\field+4($s0)
    sw      \c,\field+8($s0)
    .endm

pbc_start:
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
    li      $s1,PBC_CODE
    move    $t0,$s1
    addiu   $t1,$s1,pbc_end-pbc_start
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    move    $t0,$s0
    addiu   $t1,$s0,PBC_CLOCK_BYTES
2:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    sltu    $t2,$t0,$t1
    bnez    $t2,2b
     nop
    lw      $s2,PBC_ORIGIN($s0)
    lw      $s4,PBC_AGE($s0)
    lw      $s5,PBC_TARGET($s0)
    lui     $s6,0xa460
    lw      $s7,PBC_OP($s0)
    sync
    sru_refresh_poll
    beqz    $v1,.Lreturn
     move   $s3,$t7
    sw      $v0,PBC_EDGE_LO($s0)
    sw      $s3,PBC_EDGE_HI($s0)
    lw      $t0,16($t9)
    sw      $t0,PBC_BANK($s0)
    addiu   $s3,$s3,PBC_LEAD
    bltz    $s4,.Lprobe
     nop

.Lstart_dma:
    /* A negative-age PIO changes CART_ADDR by itself. Re-arm the
       same source at this site in every arm, before the offer gate. */
    lw      $t0,PBC_CART($s0)
    mfc0    $t1,$9
pbc_source:
    sw      $t0,4($s6)
    sync
    mfc0    $t2,$9
    sw      $t1,PBC_SETUP_LO($s0)
    sw      $t2,PBC_SETUP_HI($s0)
pbc_offer_gate:
7:  mfc0    $t0,$9
    subu    $t0,$t0,$s3
    bltz    $t0,7b
     nop
    lw      $a3,PBC_PHASE($s0)
    lw      $a0,PBC_ACTIVE($s0)
    ori     $a1,$zero,PBC_BYTES-1
    addiu   $t9,$s1,.Lrunway-pbc_start+20
    accu_count_phase_jump $s2
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Loffer
     nop
.Loffer:
    stamp   $t0,$t1,$s3
    beqz    $a0,.Lmock_offer
     nop
pbc_offer:
    sw      $a1,12($s6)
    b       .Lstore_offer
     mfc0   $t2,$9
.Lmock_offer:
    nop
    b       .Lstore_offer
     mfc0   $t2,$9
.Lstore_offer:
    record  PBC_OFFER,$t0,$t1,$s3
    sw      $t2,PBC_OFFER_CLOSE($s0)
    bltz    $s4,.Lfinish
     nop
    beqz    $s7,.Lfinish
     nop

.Lprobe:
pbc_probe_gate:
    addu    $t2,$s3,$s4
8:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,8b
     nop
.Lmeasure:
    addiu   $t9,$s7,-PBC_SHAM
    move    $v0,$zero
    stamp   $t0,$t1,$t2
    beqz    $t9,.Lsham
     nop
pbc_read:
    lw      $v0,0($s5)
    or      $v0,$v0,$zero
    b       .Lclose
     nop
.Lsham:
    or      $v0,$zero,$zero
    or      $v0,$v0,$zero
    b       .Lclose
     nop
.Lclose:
    stamp   $t3,$t4,$t5
    addiu   $t9,$s7,-PBC_LW_STATUS
    bnez    $t9,.Lrecord_probe
     nop
    mfc0    $t6,$9
pbc_status:
    lw      $a0,16($s6)
    or      $a0,$a0,$zero
    mfc0    $t7,$9
    sw      $t6,PBC_STATUS_LO($s0)
    sw      $t7,PBC_STATUS_HI($s0)
    sw      $a0,PBC_STATUS_VALUE($s0)
.Lrecord_probe:
    record  PBC_OPEN,$t0,$t1,$t2
    record  PBC_CLOSE,$t3,$t4,$t5
    sw      $v0,PBC_VALUE($s0)
    bltz    $s4,.Lstart_dma
     nop
.Lfinish:
    lw      $t0,PBC_ACTIVE($s0)
    beqz    $t0,.Ldone
     addiu  $t3,$s3,896
    lui     $t4,0xa430
9:  mfc0    $t0,$9
    subu    $t0,$t0,$t3
    bltz    $t0,9b
     nop
    addiu   $t3,$s3,10000
    move    $a0,$zero
    move    $a1,$zero
10: mfc0    $t0,$9
pbc_terminal:
    lw      $t1,8($t4)
    mfc0    $t2,$9
    andi    $t5,$t1,0x10
    bnez    $t5,11f
     subu   $t6,$t2,$t3
    move    $a0,$t0
    bltz    $t6,10b
     move   $a1,$t2
    move    $t0,$zero
    move    $t2,$zero
11: sw      $a0,PBC_IRQ_LAST_LO($s0)
    sw      $a1,PBC_IRQ_LAST_HI($s0)
    sw      $t0,PBC_IRQ_LO($s0)
    sw      $t2,PBC_IRQ_HI($s0)
    sw      $t1,PBC_MI($s0)
.Ldone:
    ori     $t0,$zero,1
    sw      $t0,PBC_DONE($s0)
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

    /* The late-window scopes replace only the two early gate slots.
       v1 and t8 carry the target Count and half for the final stamp.
       A coarse wait leaves 0..127 selectable clocks in the resident
       runway. From the second sampled Count to the branch into the
       normal stamp is 18 clocks before any selected NOPs. */
    .macro pbc_exact_gate target,adjustment
    addiu   $a3,$v1,-44
.Lwait_exact\@:
    mfc0    $t0,$9
    subu    $t1,$t0,$a3
    bltz    $t1,.Lwait_exact\@
     nop
    addiu   $t9,$s1,.Lend_exact\@-pbc_start
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    subu    $t6,$t7,$t6
    subu    $t2,$v1,$t7
    sll     $t2,$t2,1
    addu    $t2,$t2,$t8
    addu    $t2,$t2,$t6
    addiu   $t2,$t2,-(28+\adjustment)
    sltiu   $t1,$t2,128
    beqz    $t1,.Lreturn
     nop
    sll     $t2,$t2,2
    subu    $t9,$t9,$t2
    jr      $t9
     nop
    .rept 127
    nop
    .endr
.Lend_exact\@:
    b       \target
     nop
    .endm

pbc_dense_offer:
    /* Round the BANK lead up to the next guarded phase-zero Count.
       The offer moves within that epoch. The probe uses the same
       epoch and stays at its own requested PClock. */
    subu    $t7,$s3,$s2
    fold    16,0xffff
    fold    8,0xff
    fold    4,0xf
    fold    2,3
    fold    2,3
    fold    2,3
    reduce  3
    beqz    $t7,1f
     ori    $t3,$zero,3
    subu    $t3,$t3,$t7
    addu    $s3,$s3,$t3
1:  sw      $s3,PBC_DENSE_EPOCH($s0)
    lw      $a0,PBC_ACTIVE($s0)
    ori     $a1,$zero,PBC_BYTES-1
    lw      $t0,PBC_PHASE($s0)
    srl     $v1,$t0,1
    addu    $v1,$v1,$s3
    andi    $t8,$t0,1

    /* Open the next 2 KiB row in the same bank late in the BANK lead.
       The DMA starts with its destination row closed. */
    addiu   $a3,$v1,-80
2:  mfc0    $t0,$9
    subu    $t1,$t0,$a3
    bltz    $t1,2b
     nop
    li      $t0,0xa0000000 | PBC_ROW_PRIMER
    lw      $t0,0($t0)
    or      $t0,$t0,$zero
    pbc_exact_gate .Loffer,0

pbc_dense_probe:
    lw      $t0,PBC_DENSE_EPOCH($s0)
    srl     $v1,$s4,1
    addu    $v1,$v1,$t0
    andi    $t8,$s4,1
    pbc_exact_gate .Lmeasure,2
    .balign 32
pbc_end:
    .set pop
