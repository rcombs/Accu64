#include "reset_timing_layout.h"

    .set push
    .set noat
    .set noreorder
    .section .rodata.reset_timing,"a",@progbits
    .balign 32
    .globl rit_wait, rit_wait_end, rit_watch_vector, rit_watch_load, rit_watch_epc
    .globl rit_watch_load_end, rit_watch_handler, rit_watch_handler_end
    .globl rit_prenmi_callback
rit_wait:
    /* a0 is the Count budget, a1 selects SDK PRE-NMI delivery.
       The no-watch control masks interrupts and reads IP4 directly.
       Both visits keep devices quiet until reset or timeout. */
    lui     $t0,RIT_RETAIN>>16
    ori     $t0,$t0,RIT_RETAIN&0xffff
    mfc0    $t1,$9
    nop
    nop
    sw      $t1,RIT_BEGIN($t0)
    bnez    $a1,7f
     move   $a2,$t1
1:
    mfc0    $t2,$9
    mfc0    $t3,$13
    subu    $t4,$t2,$t1
    andi    $v1,$t3,RIT_IP4
    bnez    $v1,2f
     sltu   $t4,$t4,$a0
    beqz    $t4,5f
     move   $a2,$t2
    b       1b
     nop
2:
    mfc0    $t4,$9
    sw      $a2,RIT_NEGATIVE($t0)
    sw      $t3,RIT_CAUSE($t0)
    sw      $t4,RIT_POSITIVE($t0)
    ori     $t5,$zero,RIT_PRENMI
    sw      $t5,RIT_STATE($t0)
    addiu   $t5,$t0,RIT_SAMPLE_A
    addiu   $t6,$t4,-RIT_PERIOD

    /* Alternate aligned value/complement checkpoints. Even if NMI
       interrupts an update, the other slot can still be verified. */
3:
    mfc0    $t2,$9
    nop
    nop
    subu    $t4,$t2,$t1
    sltu    $t4,$t4,$a0
    beqz    $t4,5f
     subu   $t4,$t2,$t6
    sltiu   $t4,$t4,RIT_PERIOD
    bnez    $t4,3b
     nor    $t8,$t2,$zero
    dsll32  $t7,$t2,0
    dsll32  $t8,$t8,0
    dsrl32  $t8,$t8,0
    or      $t7,$t7,$t8
    sd      $t7,0($t5)
    xori    $t5,$t5,8
    b       3b
     move   $t6,$t2
5:
    jr      $ra
     move   $v0,$zero
7:
    mfc0    $t2,$9
    lw      $t3,RIT_STATE($t0)
    subu    $t4,$t2,$t1
    sltu    $t4,$t4,$a0
    beqz    $t4,5b
     xori   $t3,$t3,RIT_PRENMI_SDK
    bnez    $t3,7b
     nop
    lw      $t4,RIT_POSITIVE($t0)
    addiu   $t5,$t0,RIT_SAMPLE_A
    b       3b
     addiu  $t6,$t4,-RIT_PERIOD
rit_wait_end:

    .balign 16
rit_prenmi_callback:
    mfc0    $t0,$9      /* SDK callback entry, after its interrupt prologue. */
    lui     $t1,RIT_RETAIN>>16
    ori     $t1,$t1,RIT_RETAIN&0xffff
    sw      $t0,RIT_POSITIVE($t1)
    mfc0    $t0,$14
    mfc0    $t2,$13
    ori     $t3,$zero,RIT_PRENMI_SDK
    sw      $t0,RIT_NEGATIVE($t1) /* EPC rather than a polling boundary. */
    sw      $t2,RIT_CAUSE($t1)
    jr      $ra
     sw     $t3,RIT_STATE($t1)

    .balign 16
rit_watch_vector:
    mfc0    $k1,$9      /* First instruction at the regular application vector. */
    j       RIT_WATCH_HANDLER
     nop
    nop

    .balign 16
rit_watch_load:
    lui     $t0,0xa404
rit_watch_epc:
    lw      $v0,0x10($t0)
    jr      $ra
     nop
rit_watch_load_end:

    .balign 16
rit_watch_handler:
    lui     $k0,RIT_WATCH_SAMPLE>>16
    sw      $k1,(RIT_WATCH_SAMPLE&0xffff)($k0)
    mfc0    $k1,$13
    mtc0    $zero,$18   /* One shot. ERET reissues the application's harmless LW. */
    nop
    sw      $k1,((RIT_WATCH_SAMPLE&0xffff)+4)($k0)
    mfc0    $k1,$14
    nop
    nop
    sw      $k1,((RIT_WATCH_SAMPLE&0xffff)+8)($k0)
    mfc0    $k1,$12
    nop
    nop
    sw      $k1,((RIT_WATCH_SAMPLE&0xffff)+12)($k0)
    eret
     nop
rit_watch_handler_end:
    .set pop
