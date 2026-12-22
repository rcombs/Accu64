#include "rdp_load_pipe_freeze_layout.h"

    .section .text.accu64.after_scopes.final.10.rdp_load_pipe_freeze_program,"ax",@progbits
    .set noreorder
    .set noat
    .balign 32
    .globl accu_rdp_short_freeze, accu_rdp_short_freeze_end
    .globl accu_rdp_short_freeze_offer, accu_rdp_short_freeze_set, accu_rdp_short_freeze_clear
    .globl accu_rdp_short_freeze_read, accu_rdp_short_freeze_irq, accu_rdp_short_freeze_extra

    .macro wait_age age
    addu    $t8,$s0,\age
.Lwait\@:
    mfc0    $t6,$9
    subu    $v0,$t6,$t8
    bltz    $v0,.Lwait\@
     nop
    .endm

    /* a0: fixed plan, a1: observer address, a2: observation position.
       Keep the stamps and values in registers until the scheduled writes
       and the independent IRQ observation are complete. */
accu_rdp_short_freeze:
    addiu   $sp,$sp,-40
    sw      $s0,0($sp)
    sw      $s1,4($sp)
    sw      $s2,8($sp)
    sw      $s3,12($sp)
    sw      $s4,16($sp)
    sw      $s5,20($sp)
    sw      $s6,24($sp)
    sw      $s7,28($sp)
    sw      $ra,32($sp)
    sw      $gp,36($sp)
    bgezal  $zero,1f
     nop
1:
    addiu   $v0,$ra,accu_rdp_short_freeze-1b
    addiu   $t0,$ra,accu_rdp_short_freeze_end-1b
2:
    cache   0x14,0($v0)
    addiu   $v0,$v0,32
    bne     $v0,$t0,2b
     nop
    lw      $a3,FREEZE_END($a0)
    lw      $t1,FREEZE_SET_AGE($a0)
    lw      $t2,FREEZE_CLEAR_AGE($a0)
    lw      $t3,FREEZE_READ_AGE($a0)
    lw      $t4,FREEZE_SET_WORD($a0)
    lw      $t5,FREEZE_CLEAR_WORD($a0)
    lw      $t9,FREEZE_EXTRA_AGE($a0)
    lui     $t0,0xa410
    mfc0    $t6,$9
    lw      $v0,16($t0)
    or      $v0,$v0,$zero
    mfc0    $v1,$9
    sw      $t6,FREEZE_CLOCK($a0)
    sw      $v0,FREEZE_CLOCK+4($a0)
    sw      $v1,FREEZE_CLOCK+8($a0)

    .balign 32
    mfc0    $s0,$9
accu_rdp_short_freeze_offer:
    sw      $a3,4($t0)
    sync
    mfc0    $s1,$9
    bnez    $a2,.Lpre_pair
     addiu  $v0,$a2,-FREEZE_STATUS_PAIR
    bal     .Lread
     nop
    b       .Lset
     nop
.Lpre_pair:
    bnez    $v0,.Lset
     nop
    bal     .Lextra
     nop
.Lset:
    wait_age $t1
    .balign 32
    mfc0    $s2,$9
accu_rdp_short_freeze_set:
    sw      $t4,12($t0)
    sync
    mfc0    $s3,$9
    addiu   $v0,$a2,-FREEZE_TMEM_PAIR
    bnez    $v0,.Lheld
     nop
    bal     .Lextra
     nop
.Lheld:
    addiu   $v0,$a2,-FREEZE_POST
    beqz    $v0,.Lclear
     nop
    sltiu   $v0,$a2,1
    bnez    $v0,.Lclear
     nop
    bal     .Lread
     nop
.Lclear:
    wait_age $t2
    .balign 32
    mfc0    $s4,$9
accu_rdp_short_freeze_clear:
    sw      $t5,12($t0)
    sync
    mfc0    $s5,$9
    addiu   $v0,$a2,-FREEZE_POST
    bnez    $v0,.Lcheck_irq
     nop
    bal     .Lread
     nop
.Lcheck_irq:
    move    $t1,$zero
    move    $t2,$zero
    move    $t3,$zero
    move    $t4,$zero
    move    $t5,$zero
    addiu   $v0,$a2,-FREEZE_MI
    bnez    $v0,.Lstore
     move   $t6,$zero
    andi    $v0,$s7,0x20
    beqz    $v0,.Lstart_poll
     nop
    move    $t4,$s6
    move    $t5,$s7
    b       .Lstore
     move   $t6,$t7
.Lstart_poll:
    move    $t1,$s6
    move    $t2,$s7
    move    $t3,$t7
    .balign 32
.Lpoll:
    mfc0    $t4,$9
accu_rdp_short_freeze_irq:
    lw      $t5,0($a1)
    or      $t5,$t5,$zero
    mfc0    $t6,$9
    andi    $v0,$t5,0x20
    bnez    $v0,.Lstore
     subu   $v1,$t6,$s0
    move    $t1,$t4
    move    $t2,$t5
    move    $t3,$t6
    sltiu   $v1,$v1,FREEZE_POLL_LIMIT
    bnez    $v1,.Lpoll
     nop
    move    $t4,$zero
    move    $t5,$zero
    move    $t6,$zero
.Lstore:
    sw      $s0,FREEZE_OFFER($a0)
    sw      $s1,FREEZE_OFFER+4($a0)
    sw      $s2,FREEZE_SET($a0)
    sw      $s3,FREEZE_SET+4($a0)
    sw      $s4,FREEZE_CLEAR($a0)
    sw      $s5,FREEZE_CLEAR+4($a0)
    sw      $s6,FREEZE_SAMPLE($a0)
    sw      $s7,FREEZE_SAMPLE+4($a0)
    sw      $t7,FREEZE_SAMPLE+8($a0)
    sw      $t1,FREEZE_IRQ($a0)
    sw      $t2,FREEZE_IRQ+4($a0)
    sw      $t3,FREEZE_IRQ+8($a0)
    sw      $t4,FREEZE_IRQ+12($a0)
    sw      $t5,FREEZE_IRQ+16($a0)
    sw      $t6,FREEZE_IRQ+20($a0)
    sltiu   $v0,$a2,FREEZE_STATUS_PAIR
    bnez    $v0,.Lrestore
     nop
    sw      $a3,FREEZE_EXTRA($a0)
    sw      $gp,FREEZE_EXTRA+4($a0)
    sw      $t9,FREEZE_EXTRA+8($a0)
.Lrestore:
    lw      $s0,0($sp)
    lw      $s1,4($sp)
    lw      $s2,8($sp)
    lw      $s3,12($sp)
    lw      $s4,16($sp)
    lw      $s5,20($sp)
    lw      $s6,24($sp)
    lw      $s7,28($sp)
    lw      $ra,32($sp)
    lw      $gp,36($sp)
    jr      $ra
     addiu  $sp,$sp,40
.Lread:
    wait_age $t3
    .balign 32
    mfc0    $s6,$9
accu_rdp_short_freeze_read:
    lw      $s7,0($a1)
    or      $s7,$s7,$zero
    mfc0    $t7,$9
    jr      $ra
     nop
.Lextra:
    wait_age $t9
    .balign 32
    mfc0    $a3,$9
accu_rdp_short_freeze_extra:
    lw      $gp,0($a1)
    or      $gp,$gp,$zero
    mfc0    $t9,$9
    jr      $ra
     nop
    .balign 32
accu_rdp_short_freeze_end:
