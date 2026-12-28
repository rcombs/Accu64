#include "pif_zero_timer_layout.h"

    .section .rodata.accu64.after_scopes.final.183.pif_zero_timer,"a",@progbits
    .balign 32
    .globl pzt_image,pzt_end,pzt_slot,pzt_return,pzt_after,pzt_store,pzt_sham
    .globl pzt_irq,pzt_fallback,pzt_stream
    .globl pzt_warm_limit,pzt_open_route,pzt_mark
    .globl pzt_turn,pzt_turn_early2,pzt_turn_early1,pzt_turn_slot,pzt_turn_save,pzt_turn_end,pzt_turn_lw
    .globl pzt_line_start,pzt_line_ready,pzt_register_bank,pzt_register_bank_end
    .globl pzt_seed_value,pzt_load_register_value

pzt_image:
    /* Same scratch footprint and entry convention as PZF1. Warm
       the vector, handler, cached control, and all trace lines.
       Nothing after the warm path accesses the stack until return. */
    li      $t0,PZT_VECTOR
    cache   0x14,0($t0)
    li      $t0,PZT_HANDLER
    addiu   $t1,$t0,0x100+PZT_STREAM_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    sltu    $t2,$t0,$t1
    bnez    $t2,1b
     nop
    move    $t0,$a0
    addiu   $t1,$a0,PZT_TRACE_BYTES
1:  lw      $zero,0($t0)
    addiu   $t0,$t0,16
    sltu    $t2,$t0,$t1
    bnez    $t2,1b
     nop
    pzf_begin pzt_end-pzt_image,.Lpzt_restore,pzt_warm_limit,pzt_line_start,pzt_line_ready

    /* Follow the same settled PIF RAM anchor. Read RI close to
       launch and place the six fixed opening cuts after that read.
       The two cached launch taps precede the redirect to uncached code. */
1:  bnez    $a3,1b
     addiu  $a3,$a3,-1
    lui     $v0,0xa470
    mfc0    $a3,$9
    lw      $v1,16($v0)
    sw      $a3,PZT_RI_OPEN($a0)
    sw      $v1,PZT_RI($a0)
    lui     $ra,%hi(PRR_CODE+pzt_return-pzt_image)
    addiu   $ra,$ra,%lo(PRR_CODE+pzt_return-pzt_image)
pzt_seed_value:
    li      $s5,PZT_SEED
    lui     $v0,%hi(PRR_CODE+.Lpzt_pad_end-pzt_image)
    addiu   $v0,$v0,%lo(PRR_CODE+.Lpzt_pad_end-pzt_image)
    sll     $s6,$s6,2
    subu    $v0,$v0,$s6
    jr      $v0
     nop
    .space  20,0
.Lpzt_pad_end:
    lw      $v0,PZT_OFFSET($a0)
    lw      $a3,PZT_STATUS($a0)
    li      $v1,0xffff7ffe
    and     $v1,$a3,$v1
    pzf_taps $t7,$t8,$t9
pzt_open_route:
    nop
    nop
    nop
    addu    $v0,$v0,$t9
    mtc0    $v0,$11
    sw      $v0,PZT_COMPARE($a0)
    mtc0    $a3,$12
    nop
    nop
    nop
    mfc0    $s6,$9
    nop
    nop
    mfc0    $a3,$9
    jr      $a1
pzt_slot:
     nop
pzt_return:
    mtc0    $v1,$12
    nop
    nop
    nop
pzt_after:
    nop
    pzf_taps $a1,$a2,$at
    mfc0    $v1,$13
    sw      $v1,PZT_RETURN_CAUSE($a0)
    sw      $s6,PZT_LAUNCH($a0)
    sw      $a3,PZT_LAUNCH+4($a0)
    pzf_save PZF_ANCHOR_OPEN,$t0,$t1,$t2
    pzf_save PZF_ANCHOR_CLOSE,$t4,$t5,$t6
    pzf_save PZF_OPEN,$t7,$t8,$t9
    pzf_save PZF_CLOSE,$a1,$a2,$at
    sw      $t3,PZF_ANCHOR_VALUE($a0)
pzt_mark:
    sw      $v0,PZF_WITNESS($a0)
    lw      $t0,24($s3)
    lw      $t1,8($s4)
    mfc0    $t2,$9
    sw      $t0,PZF_POST_STATUS($a0)
    sw      $t1,PZF_POST_MI($a0)
    sw      $t2,PZF_POST_COUNT($a0)
.Lpzt_restore:
    sw      $s0,PZF_PRE_STATUS($a0)
    sw      $s1,PZF_PRE_MI($a0)
    sw      $s2,PZF_QUIET_START($a0)
    sw      $s7,PZF_BANK($a0)
    sw      $fp,PZF_BANK+4($a0)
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
     daddiu $sp,$sp,80
    .balign 32
pzt_end:
pzt_turn:
    /* The redirect and this NOP replace the original three-clock
       separation from the final opening stamp to Compare setup.
       The two independent cached slots follow both launch taps. */
    nop
    addu    $v0,$v0,$t9
    mtc0    $v0,$11
    sw      $v0,PZT_COMPARE($a0)
    mtc0    $a3,$12
    nop
    nop
    nop
    mfc0    $s6,$9
    nop
    nop
    mfc0    $a3,$9
pzt_turn_early2:
    or      $v1,$v1,$zero
pzt_turn_early1:
    or      $v1,$v1,$zero
    jr      $a1
pzt_turn_slot:
     or     $v1,$v1,$zero

pzt_turn_save:
    sw      $v0,PZF_WITNESS($a0)
    sltu    $s5,$zero,$s5
    sw      $s5,PZF_WITNESS+4($a0)
    .word   0x08000000 | (((PRR_CODE + pzt_mark + 8 - pzt_image) >> 2) & 0x03ffffff)
     nop
    .balign 32
pzt_turn_end:
pzt_turn_lw:
    lw      $s5,0($a2)
pzt_store:
    sw      $s5,0($a2)
pzt_sham:
    or      $s5,$s5,$zero
pzt_load_register_value:
    lw      $s5,PZT_REGISTER_VALUE($a0)
    nop

    /* Copy over the beam poll in the stopped-VI profile. A timeout
       leaves equal endpoints, which the guest reports as invalid. */
pzt_register_bank:
    sru_refresh_poll 2048
    move    $t0,$v0
    move    $t5,$t7
pzt_register_bank_end:

    .balign 32
pzt_irq:
    /* The installed vector already read Count into k1. Preserve
       all worker registers and forward any other cause to the
       saved SDK jump. The timer handler never writes EPC. */
    mfc0    $k0,$13
    andi    $k0,$k0,0xff7c
    xori    $k0,$k0,0x8000
    bnez    $k0,pzt_fallback
     nop
    lui     $k0,%hi(PZT_LIVE)
    addiu   $k0,$k0,%lo(PZT_LIVE)
    bne     $a0,$k0,pzt_fallback
     nop
    sw      $k1,PZT_ENTRY($k0)
    mfc0    $k1,$14
    sw      $k1,PZT_EPC($k0)
    mfc0    $k1,$13
    sw      $k1,PZT_CAUSE($k0)
    mfc0    $k1,$12
    sw      $k1,PZT_EXCEPTION_SR($k0)
    mfc0    $k1,$11
    sw      $k1,PZT_INTERRUPT_COMPARE($k0)
    mtc0    $k1,$11
    lui     $k1,0xa470
    lw      $k1,16($k1)
    sw      $k1,PZT_INTERRUPT_RI($k0)
    mfc0    $k1,$13
    sw      $k1,PZT_ACK($k0)
    eret
     nop
pzt_fallback:
    nop
    nop
    .org pzt_irq+PZT_HANDLER_BYTES

pzt_stream:
    .space 4*PZT_STREAM_WORDS,0
    jr      $ra
     ori    $v0,$zero,PZF_TAG
