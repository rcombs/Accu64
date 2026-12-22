#include "si_repeat_layout.h"

    .section .rodata.accu64.after_scopes.final.3.zz_si_repeat,"a",@progbits
    .set noreorder
    .set noat
    .set mips3
    .balign 32
    .globl accu_si_repeat, accu_si_repeat_end
    .globl accu_si_repeat_issuer, accu_si_repeat_poll, accu_si_repeat_rd64b
    .globl accu_si_repeat_load, accu_si_repeat_xor, accu_si_repeat_store
    .globl accu_si_repeat_patch

    .macro pair out, first, second
    dsll32  \out,\first,0
    dsll32  $t8,\second,0
    dsrl32  $t8,$t8,0
    or      \out,\out,$t8
    .endm

    .macro spill value, first, second
    dsrl32  $t8,\value,0
    sw      $t8,\first($s0)
    sw      \value,\second($s0)
    .endm

/* Run every predecessor through the same short CPU path. The final
   predecessor's timestamps remain in registers across the next offer. */
accu_si_repeat:
    addiu   $sp,$sp,-88
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $fp,64($sp)
    sd      $gp,72($sp)
    sd      $ra,80($sp)
    bal     1f
     move   $s0,$a0
1:  addiu   $t0,$ra,accu_si_repeat-1b
    addiu   $t1,$t0,accu_si_repeat_end-accu_si_repeat
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync

    lw      $s1,0($s0)              /* uncached reply */
    lw      $s2,4($s0)              /* uncached result destination */
    lw      $s3,8($s0)              /* known neutral value */
    lw      $s4,12($s0)             /* deadline from the idle close */
    lw      $s5,16($s0)             /* copy gate from the idle close */
    lw      $s6,20($s0)             /* observe final raw MI.SI */
    lw      $s7,24($s0)             /* cached or uncached issuer PC */
    lw      $t3,28($s0)             /* read ordinal countdown */
    cache   0x04,0($s7)
    nop
    nop
    nop
    mfc0    $t4,$28
    sw      $t4,SI_REPEAT_TAG($s0)
    addiu   $t8,$ra,accu_si_repeat_poll-1b
    cache   0x04,0($t8)
    nop
    nop
    nop
    mfc0    $t4,$28
    sw      $t4,SI_REPEAT_POLL_TAG($s0)
    lui     $t0,0xa480
    sll     $t1,$s1,9
    srl     $t1,$t1,9
    lui     $t2,0x1fc0
    ori     $t2,$t2,0x07c0

.Loffer:
    jalr    $s7
     nop
    move    $a2,$v0
    move    $a3,$v1
    addiu   $t8,$t3,-1
    bnez    $t8,.Lstatus
     move   $t5,$zero
    bnez    $s6,.Lirq_entry
     nop
.Lstatus:
    mfc0    $t6,$9
accu_si_repeat_poll:
    lw      $t4,24($t0)
    mfc0    $t7,$9
    andi    $t8,$t4,3
    beqz    $t8,.Lidle
     nop
    subu    $t8,$t7,$a2
    srl     $t8,$t8,17
    beqz    $t8,.Lstatus
     move   $t5,$t6
    b       .Lexit
     nop

.Lirq_entry:
    lui     $t9,0xa430
.Lirq:
    mfc0    $t6,$9
    lw      $t4,8($t9)
    mfc0    $t7,$9
    andi    $t8,$t4,2
    bnez    $t8,.Lrecord
     nop
    subu    $t8,$t7,$a2
    srl     $t8,$t8,17
    beqz    $t8,.Lirq
     move   $t5,$t6
    b       .Lexit
     nop

.Lidle:
    addiu   $t8,$t3,-1
    beqz    $t8,.Lrecord
     nop
.Lcopy_gate:
    mfc0    $t8,$9
    subu    $t8,$t8,$t7
    sltu    $t8,$t8,$s5
    bnez    $t8,.Lcopy_gate
     nop
    mfc0    $v0,$9
accu_si_repeat_load:
    lw      $t9,28($s1)
    mfc0    $v1,$9
accu_si_repeat_xor:
    xor     $a0,$t9,$t3
    mfc0    $fp,$9
accu_si_repeat_store:
    sw      $a0,0($s2)
    mfc0    $gp,$9
    sw      $zero,24($t0)           /* clear SI IRQ for the next read */
    addiu   $t8,$t3,-2
    bnez    $t8,.Lgate
     nop

    /* The final read needs no CPU copy, so reuse its address and
       copy configuration registers for the predecessor trace. */
    pair    $s1,$v0,$v1
    pair    $s2,$fp,$gp
    pair    $s3,$a2,$a3
    pair    $s5,$t5,$t6
    pair    $fp,$t7,$t4
    move    $gp,$t9
.Lgate:
    mfc0    $t8,$9
    subu    $t8,$t8,$t7
    sltu    $t8,$t8,$s4
    bnez    $t8,.Lgate
     nop
    b       .Loffer
     addiu  $t3,$t3,-1

.Lrecord:
    spill   $s3,SI_REPEAT_PREVIOUS,SI_REPEAT_PREVIOUS+4
    spill   $s5,SI_REPEAT_BUSY,SI_REPEAT_IDLE
    spill   $fp,SI_REPEAT_IDLE+4,SI_REPEAT_STATUS
    spill   $s1,SI_REPEAT_LOAD,SI_REPEAT_LOAD+4
    spill   $s2,SI_REPEAT_STORE,SI_REPEAT_STORE+4
    sw      $a2,SI_REPEAT_OFFER($s0)
    sw      $a3,SI_REPEAT_OFFER+4($s0)
    sw      $t6,SI_REPEAT_EDGE($s0)
    sw      $t7,SI_REPEAT_EDGE+4($s0)
    sw      $t5,SI_REPEAT_EDGE_NEGATIVE($s0)
    sw      $t4,SI_REPEAT_EDGE_VALUE($s0)
    sw      $gp,SI_REPEAT_COPIED($s0)
    sw      $t3,SI_REPEAT_COMPLETE($s0)

.Lexit:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $fp,64($sp)
    ld      $gp,72($sp)
    ld      $ra,80($sp)
    jr      $ra
     addiu  $sp,$sp,88

    .balign 32
accu_si_repeat_issuer:
    sw      $t1,0($t0)
    mfc0    $v0,$9
accu_si_repeat_rd64b:
    sw      $t2,4($t0)
    sync
    mfc0    $v1,$9
    jr      $ra
     nop
    .balign 32
accu_si_repeat_end:

/* Same instruction slots with a known independent value, or no
   data-memory traffic. The uncached offer uses the same issuer bytes. */
accu_si_repeat_patch:
    addu    $t9,$s3,$zero
    xor     $a0,$s3,$t3
    addu    $zero,$a0,$zero
