#include "rdp_command_slots_layout.h"

    .set noreorder
    .set noat
    .set mips3
    .section .rodata.accu64.after_scopes.final.3.zz_rdp_command_slots,"a",@progbits
    .balign 32
    .globl accu_rdp_slot_observer, accu_rdp_slot_observer_end

    .macro wait_clock deadline
1:  mfc0    $t0,$9
    subu    $t1,$t0,\deadline
    bltz    $t1,1b
     nop
    .endm

    .macro bracket_reg dest, reg, off
    mfc0    $t0,$9
    lw      $t1,\off(\reg)
    mfc0    $t2,$9
    sw      $t0,\dest($s0)
    sw      $t1,\dest+4($s0)
    sw      $t2,\dest+8($s0)
    .endm

/* Cached, relocatable observer. Only one kind of observation is made
   in a visit. Tuple reads are individually timestamped. */
accu_rdp_slot_observer:
    addiu   $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $fp,64($sp)
    sd      $ra,72($sp)
    bal     1f
     move   $s0,$a0
1:  addiu   $t0,$ra,accu_rdp_slot_observer-1b
    addiu   $t1,$t0,accu_rdp_slot_observer_end-accu_rdp_slot_observer
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop

    lw      $t0,0($s0)           /* START */
    lw      $t1,4($s0)           /* first END */
    lw      $s3,8($s0)           /* optional extended END */
    lw      $s4,12($s0)          /* extension delay */
    lw      $s5,16($s0)          /* observation delay */
    lw      $s6,20($s0)          /* observation kind */
    lw      $s7,24($s0)          /* uncached pixel address */
    lw      $fp,28($s0)          /* terminal CURRENT */
    lui     $s2,0xa410
    sw      $t0,0($s2)
    sync
    move    $v1,$t1
    mfc0    $s1,$9
    addiu   $s1,$s1,256
    sw      $s1,SLOT_GATE($s0)
    wait_clock $s1
    mfc0    $t0,$9
    sw      $v1,4($s2)
    sync
    mfc0    $t1,$9
    sw      $t0,SLOT_OFFER($s0)
    sw      $t1,SLOT_OFFER+4($s0)

    sltu    $t0,$s5,$s4
    addu    $s4,$s4,$s1
    bnez    $t0,.Lcut
     addu   $s5,$s5,$s1
    beqz    $s3,.Lcut
     nop
    bal     .Lextend
     nop

.Lcut:
    wait_clock $s5
    bnez    $s6,.Lother
     nop
    bracket_reg SLOT_READS,$s2,8
    bracket_reg SLOT_READS+12,$s2,12
    bracket_reg SLOT_READS+24,$s2,4
    lui     $t4,0xa430
    bracket_reg SLOT_READS+36,$t4,8
    b       .Lafter
     nop
.Lother:
    addiu   $t0,$s6,-SLOT_PIXEL
    bnez    $t0,.Ledge
     nop
    mfc0    $t0,$9
    lhu     $t1,0($s7)
    mfc0    $t2,$9
    sw      $t0,SLOT_READS($s0)
    sw      $t1,SLOT_READS+4($s0)
    b       .Lafter
     sw     $t2,SLOT_READS+8($s0)

.Ledge:
    addiu   $s7,$s2,8
    addiu   $t0,$s6,-SLOT_IRQ
    bnez    $t0,3f
     nop
    lui     $s7,0xa430
    addiu   $s7,$s7,8
    li      $fp,0x20
3:  li      $t8,SLOT_LIMIT
    addu    $t8,$t8,$s1
    move    $t5,$zero            /* preceding negative sample */
    move    $t6,$zero
    move    $t7,$zero
4:  wait_clock $s5
    mfc0    $t0,$9
    lw      $t1,0($s7)
    mfc0    $t2,$9
    addiu   $s5,$s5,64
    subu    $t3,$t2,$t8
    bgez    $t3,.Lafter
     nop
    addiu   $t3,$s6,-SLOT_IRQ
    bnez    $t3,5f
     move   $t4,$t1
    andi    $t4,$t1,0x20
5:  beq     $t4,$fp,6f
     nop
    move    $t5,$t0
    move    $t6,$t1
    b       4b
     move   $t7,$t2
6:  sw      $t0,SLOT_READS($s0)
    sw      $t1,SLOT_READS+4($s0)
    sw      $t2,SLOT_READS+8($s0)
    sw      $t5,SLOT_READS+12($s0)
    sw      $t6,SLOT_READS+16($s0)
    sw      $t7,SLOT_READS+20($s0)

.Lafter:
    beqz    $s3,.Ldone
     nop
    bal     .Lextend
     nop
.Ldone:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $fp,64($sp)
    ld      $ra,72($sp)
    jr      $ra
     addiu  $sp,$sp,80

.Lextend:
    wait_clock $s4
    mfc0    $t0,$9
    sw      $s3,4($s2)
    sync
    mfc0    $t1,$9
    sw      $t0,SLOT_EXTEND($s0)
    sw      $t1,SLOT_EXTEND+4($s0)
    jr      $ra
     move   $s3,$zero
    .balign 32
accu_rdp_slot_observer_end:

    .section .rodata.accu64.after_scopes.final.89.rdp_span_cost,"a",@progbits
    .balign 32
    .globl accu_rdp_quiet_irq, accu_rdp_quiet_irq_end

/* The same START/END gate as the slot observer. After END the only
   operations before the selected edge are cached instructions and
   CP0 reads. Keep every stamp in registers until completion. */
accu_rdp_quiet_irq:
    move    $a1,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,accu_rdp_quiet_irq-1b
    addiu   $t1,$t0,accu_rdp_quiet_irq_end-accu_rdp_quiet_irq
    move    $ra,$a1
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    lw      $a2,0($a0)
    lw      $a3,4($a0)
    lw      $v1,16($a0)
    lw      $a1,20($a0)
    lw      $v0,24($a0)
    lui     $t2,0xa410
    sw      $a2,0($t2)
    sync
    mfc0    $t9,$9
    addiu   $t9,$t9,256
    wait_clock $t9
    mfc0    $a2,$9
    sw      $a3,4($t2)
    sync
    mfc0    $a3,$9
    addu    $v1,$t9,$v1
    addiu   $t0,$a1,-SLOT_QWORD
    beqz    $t0,.Lqword
     nop
    li      $t8,SLOT_LIMIT
    addu    $t8,$t9,$t8
    move    $t5,$zero
    move    $t6,$zero
    move    $t7,$zero
3:  wait_clock $v1
    mfc0    $t2,$9
    mfc0    $t3,$13
    mfc0    $t4,$9
    andi    $t0,$t3,0x400
    bnez    $t0,4f
     subu   $t0,$t4,$t8
    bgez    $t0,5f
     addiu  $v1,$v1,64
    move    $t5,$t2
    move    $t6,$t3
    b       3b
     move   $t7,$t4
4:  sw      $t2,SLOT_READS($a0)
    sw      $t3,SLOT_READS+4($a0)
    sw      $t4,SLOT_READS+8($a0)
5:  sw      $t5,SLOT_READS+12($a0)
    sw      $t6,SLOT_READS+16($a0)
    sw      $t7,SLOT_READS+20($a0)
    sw      $a2,SLOT_OFFER($a0)
    sw      $a3,SLOT_OFFER+4($a0)
    jr      $ra
     sw     $t9,SLOT_GATE($a0)

.Lqword:
    wait_clock $v1
    mfc0    $t2,$9
    ld      $t3,0($v0)
    mfc0    $t4,$9
    dsrl32  $t0,$t3,0
    sw      $t2,SLOT_READS($a0)
    sw      $t0,SLOT_READS+4($a0)
    sw      $t4,SLOT_READS+8($a0)
    move    $t5,$zero
    move    $t7,$zero
    b       5b
     move   $t6,$t3
    .balign 32
accu_rdp_quiet_irq_end:
