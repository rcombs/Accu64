#include "rsp_foreground.h"
#include "rsp_vector_issue.h"

    .set noreorder
    .set mips3
    .set noat
    .section .text.accu64.after_scopes.final.4.rsp_vector_dma_cpu,"ax",@progbits
    .balign 32

    /* Wait on Count only. Keep plan, live registers and clocks off the bus
       from VI alignment through the end of the resident worker. */
    .macro gate deadline
1:  mfc0    $t0,$9
    subu    $t1,$t0,\deadline
    bltz    $t1,1b
     nop
    .endm

    .globl accu_rvd_cpu, accu_rvd_cpu_end, accu_rvd_release
    .globl accu_rvd_offer_a, accu_rvd_offer_b, accu_rvd_tap
accu_rvd_cpu:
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
    move    $s0,$a1
    lw      $s1,0($a0)                 /* first offered age */
    lw      $s2,4($a0)                 /* second offered age */
    lw      $s3,8($a0)                 /* first address/value */
    lw      $s4,12($a0)
    lw      $s5,16($a0)                /* second address/value */
    lw      $s6,20($a0)
    lw      $s7,24($a0)                /* one sample address */
    lw      $fp,28($a0)                /* sample age */

    li      $t0,ACCU_SCRATCH_BASE+FG_CODE_OFFSET
    addiu   $t1,$t0,FG_CODE_BYTES-32
1:  cache   0x14,0($t0)
    bne     $t0,$t1,1b
     addiu  $t0,$t0,32

    lui     $a0,0xa440
    mfc0    $v1,$9
    li      $a1,3000000
.Lprevious:
    mfc0    $t4,$9
    lw      $t0,16($a0)
    andi    $t0,$t0,0x3fe
    addiu   $t0,$t0,-190
    beqz    $t0,.Ledge
     subu   $t1,$t4,$v1
    sltu    $t1,$t1,$a1
    bnez    $t1,.Lprevious
     nop
    b       .Lrestore
     li     $v0,1
.Ledge:
    mfc0    $t2,$9
    lw      $t0,16($a0)
    mfc0    $t5,$9
    andi    $t0,$t0,0x3fe
    addiu   $t0,$t0,-192
    beqz    $t0,.Lstop
     subu   $t1,$t5,$v1
    move    $t4,$t2
    sltu    $t1,$t1,$a1
    bnez    $t1,.Ledge
     nop
    b       .Lrestore
     li     $v0,1

.Lstop:
    sw      $zero,0($a0)
    sw      $zero,16($a0)
    sync
    mfc0    $t6,$9
    addiu   $t3,$t5,RVD_RELEASE_AGE
    lui     $t2,0xa404
    li      $v0,FG_RELEASE
    gate    $t3
    mfc0    $t7,$9
accu_rvd_release:
    sw      $v0,16($t2)
    sync
    mfc0    $t8,$9
    addu    $s1,$s1,$t8
    addu    $s2,$s2,$t8
    addu    $fp,$fp,$t8

    gate    $s1
    mfc0    $t9,$9
accu_rvd_offer_a:
    sw      $s4,0($s3)                /* NOP for this client's sham */
    mfc0    $v1,$9
    gate    $s2
    mfc0    $a0,$9
accu_rvd_offer_b:
    sw      $s6,0($s5)                /* NOP for this client's sham */
    mfc0    $a1,$9

    gate    $fp
    mfc0    $a2,$9
accu_rvd_tap:
    lw      $v0,0($s7)                /* OR v0,zero,zero for no bus access */
    mfc0    $a3,$9
    li      $t3,RVD_WAIT_AGE
    addu    $t3,$t3,$t8
    gate    $t3
    mfc0    $t3,$9

    sw      $t4,0($s0)
    sw      $t5,4($s0)
    sw      $t6,8($s0)
    sw      $t7,12($s0)
    sw      $t8,16($s0)
    sw      $t9,20($s0)
    sw      $v1,24($s0)
    sw      $a0,28($s0)
    sw      $a1,32($s0)
    sw      $a2,36($s0)
    sw      $a3,40($s0)
    sw      $v0,44($s0)
    sw      $t3,48($s0)
    sync
    move    $v0,$zero
.Lrestore:
    ld      $fp,64($sp)
    ld      $s7,56($sp)
    ld      $s6,48($sp)
    ld      $s5,40($sp)
    ld      $s4,32($sp)
    ld      $s3,24($sp)
    ld      $s2,16($sp)
    ld      $s1,8($sp)
    ld      $s0,0($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .org accu_rvd_cpu+FG_CODE_BYTES
accu_rvd_cpu_end:

    /* Live VI compare driver. The leaf IRQ path uses the saved s-registers
       and never touches the foreground's timestamps, stack or poll state. */
    .section .text.accu64.after_scopes.final.38.rsp_vi_compare_cpu,"ax",@progbits
    .balign 32
    .globl accu_rvc_cpu, accu_rvc_cpu_end, accu_rvc_release, accu_rvc_dma, accu_rvc_irq, accu_rvc_signal
accu_rvc_cpu:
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
    move    $v0,$a1
    lw      $t7,0($a0)               /* raw MI bit, or zero for interrupt visit */
    lw      $t8,4($a0)               /* release from fresh beam anchor */
    lw      $t9,8($a0)               /* first raw poll from anchor */
    lw      $t6,12($a0)              /* interrupt delivery status */
    move    $s0,$zero
    move    $s1,$zero
    move    $s2,$zero
    move    $s3,$zero
    move    $s4,$zero
    move    $s5,$zero
    move    $s6,$zero
    move    $s7,$zero
    move    $fp,$zero
    addiu   $t0,$a2,accu_rvc_cpu_end-accu_rvc_cpu
1:  cache   0x14,0($a2)
    addiu   $a2,$a2,32
    bne     $a2,$t0,1b
     nop
    lui     $t2,0xa440
    mfc0    $a3,$9
    lui     $a2,0x0030
2:  mfc0    $v1,$9
    lw      $t0,16($t2)
    andi    $t0,$t0,0x3fe
    addiu   $t0,$t0,-158
    beqz    $t0,3f
     subu   $t1,$v1,$a3
    sltu    $t1,$t1,$a2
    bnez    $t1,2b
     nop
    b       .Lrvc_restore
     li     $v0,1
3:  mfc0    $t5,$9
    lw      $t0,16($t2)
    mfc0    $a0,$9
    andi    $t0,$t0,0x3fe
    addiu   $t0,$t0,-160
    beqz    $t0,4f
     subu   $t1,$a0,$a3
    move    $v1,$t5
    sltu    $t1,$t1,$a2
    bnez    $t1,3b
     nop
    b       .Lrvc_restore
     li     $v0,1
4:  sw      $zero,16($t2)           /* clear inherited VI before this compare */
    sync
    mtc0    $t6,$12
    nop
    nop
    nop
    addu    $t8,$t8,$a0
    addu    $t9,$t9,$a0
    lui     $t2,0xa404
    li      $a3,FG_RELEASE
    gate    $t8
    mfc0    $t3,$9
accu_rvc_release:
    sw      $a3,16($t2)
    sync
    mfc0    $t4,$9
    addiu   $t8,$t4,56
    li      $a3,319
    gate    $t8
    mfc0    $t5,$9
accu_rvc_dma:
    sw      $a3,8($t2)              /* NOP in the quiet visit */
    sync
    mfc0    $t6,$9
    ori     $t8,$zero,60000
    addu    $t8,$t8,$a0             /* common close, safely before another compare */
    move    $a1,$zero
    move    $a2,$zero
    move    $a3,$zero
    beqz    $t7,.Lrvc_irq_wait
     lui    $t2,0xa430
    gate    $t9
    b       .Lrvc_poll
     nop
.Lrvc_irq_wait:
    mfc0    $t9,$9
    bnez    $s0,.Lrvc_after_irq
     subu   $t0,$t9,$t8
    bltz    $t0,.Lrvc_irq_wait
     nop
    b       .Lrvc_close
     nop
.Lrvc_after_irq:
    /* The IRQ path takes no foreground MMIO sample before the decision.
       The handler's last known negative can seed the BREAK bracket. */
    li      $t7,1
    andi    $t0,$s1,1
    bnez    $t0,.Lrvc_poll
     move   $a1,$t3
    andi    $t0,$fp,1
    bnez    $t0,.Lrvc_poll
     move   $a1,$s0
    beqz    $s6,.Lrvc_poll
     move   $a1,$s4
    move    $a1,$s6
.Lrvc_poll:
    mfc0    $t9,$9
    lw      $a3,8($t2)
    mfc0    $a2,$9
    and     $t1,$a3,$t7
    bnez    $t1,.Lrvc_close
     subu   $t0,$a2,$t8
    bgez    $t0,.Lrvc_close
     move   $a1,$t9
    addiu   $t9,$t9,32
    gate    $t9
    b       .Lrvc_poll
     nop
.Lrvc_close:
    gate    $t8
    mfc0    $t0,$12
    addiu   $t1,$zero,-2
    and     $t0,$t0,$t1
    mtc0    $t0,$12
    nop
    nop
    nop
    sw      $v1,0($v0)
    sw      $a0,4($v0)
    sw      $t3,8($v0)
    sw      $t4,12($v0)
    sw      $t5,16($v0)
    sw      $t6,20($v0)
    sw      $a1,24($v0)
    sw      $a2,28($v0)
    sw      $a3,32($v0)
    sw      $s0,36($v0)
    sw      $s1,40($v0)
    sw      $s2,44($v0)
    sw      $s3,48($v0)
    sw      $s4,52($v0)
    sw      $s5,56($v0)
    sw      $s6,60($v0)
    sw      $s7,64($v0)
    sw      $fp,68($v0)
    move    $v0,$zero
.Lrvc_restore:
    ld      $fp,64($sp)
    ld      $s7,56($sp)
    ld      $s6,48($sp)
    ld      $s5,40($sp)
    ld      $s4,32($sp)
    ld      $s3,24($sp)
    ld      $s2,16($sp)
    ld      $s1,8($sp)
    ld      $s0,0($sp)
    jr      $ra
     addiu  $sp,$sp,80

    .balign 32
accu_rvc_irq:
    mfc0    $k0,$13
    nop
    andi    $k1,$k0,0x7c
    bnez    $k1,.Lrvc_other
     andi   $k1,$k0,0x400
    beqz    $k1,.Lrvc_other
     nop
    mfc0    $s0,$9
    lui     $k0,0xa430
    lw      $s1,8($k0)
    andi    $k1,$s1,8
    beqz    $k1,.Lrvc_other
     lui    $k0,0xa404
    mfc0    $s2,$9
    lw      $s3,16($k0)
    mfc0    $s4,$9
    andi    $k1,$s3,1
    bnez    $k1,1f
     li     $k1,0x400
    mfc0    $s5,$9
accu_rvc_signal:
    sw      $k1,16($k0)
    sync
    lw      $s7,16($k0)
    mfc0    $s6,$9
1:  lui     $k0,0xa440
    sw      $zero,16($k0)
    sync
    lui     $k0,0xa430
    lw      $fp,8($k0)
    /* No further exception can enter this observer before cleanup. */
    mfc0    $k0,$12
    addiu   $k1,$zero,-2
    nop
    and     $k0,$k0,$k1
    mtc0    $k0,$12
    nop
    nop
    nop
    eret
     nop
.Lrvc_other:
    j       inthandler
     nop
    .balign 32
accu_rvc_cpu_end:

    .section .rodata.accu64.after_scopes.final.38.rsp_vi_compare_sp,"a",@progbits
    .balign 8
    .globl accu_rvc_sp, accu_rvc_sp_end, accu_rvc_loop_a, accu_rvc_loop_b, accu_rvc_results_a, accu_rvc_results_b
accu_rvc_sp:
    andi    $6,$1,15
accu_rvc_loop_a:
    bnez    $6,accu_rvc_loop_a      /* fixed relative target installed with old body */
     nop
    mfc0    $6,$4                  /* RSP status, including the CPU's SIG0 request */
    nop
    andi    $6,$6,0x80
    bnez    $6,2f
     nop
accu_rvc_loop_b:
    bnez    $1,accu_rvc_loop_b
     or     $6,$zero,$zero
accu_rvc_results_a:
    b       accu_rvc_results_a
     nop
2:  ori     $4,$zero,1             /* request actually consumed by the RSP */
accu_rvc_results_b:
    b       accu_rvc_results_b
     or     $6,$zero,$zero
accu_rvc_sp_end:

    .section .text.accu64.after_scopes.final.39.rsp_access_cpu,"ax",@progbits
    .balign 32
    .globl accu_rva_cpu, accu_rva_cpu_end, accu_rva_body, accu_rva_release, accu_rva_body_end
    .globl accu_rva_mi, accu_rva_status, accu_rva_store, accu_rva_sync, accu_rva_readback, accu_rva_prefill_end
accu_rva_cpu:
    addiu   $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    lw      $s0,0($a0)               /* Saved kernel state with IE masked. */
    lw      $s1,4($a0)               /* Same state with selected EXL. */
    lw      $s2,8($a0)               /* Pixel type at the aperture. */
    lw      $s3,12($a0)              /* Release or hold HALT. */
    lw      $s4,16($a0)              /* Register fallback for MI. */
    lw      $s5,20($a0)              /* Register fallback for SP status. */
    lw      $s6,24($a0)              /* Register fallback for readback. */
accu_rva_prefill_end:
    addiu   $t0,$a2,accu_rva_cpu_end-accu_rva_cpu
1:  cache   0x14,0($a2)
    addiu   $a2,$a2,32
    bne     $a2,$t0,1b
     nop

    lui     $t2,0xa440
    lui     $t3,0xa404
    lui     $t4,0xa430
    lui     $t8,0x0030
    mfc0    $t9,$9
    li      $v1,190
2:  lw      $t0,16($t2)
    andi    $t0,$t0,0x3fe
    beq     $t0,$v1,3f
     mfc0   $t5,$9
    subu    $t1,$t5,$t9
    sltu    $t1,$t1,$t8
    bnez    $t1,2b
     nop
    b       .Lrva_return
     li     $v0,1
3:  li      $v1,192
5:  mfc0    $t7,$9
    lw      $a3,16($t2)
    mfc0    $t6,$9
    andi    $t0,$a3,0x3fe
    beq     $t0,$v1,4f
     subu   $t1,$t6,$t9
    move    $t5,$t7
    sltu    $t1,$t1,$t8
    bnez    $t1,5b
     nop
    b       .Lrva_return
     li     $v0,1
4:  sw      $s2,0($t2)
    sync
    mtc0    $s1,$12
    nop
    nop
    nop
    addiu   $a0,$t6,192
    gate    $a0
    mfc0    $t7,$9
accu_rva_release:
    sw      $s3,16($t3)
    sync
    mfc0    $t8,$9
    addiu   $a0,$t6,384
    ori     $k0,$zero,0x400          /* SET_SIG0 alone. */
    mfc0    $t9,$12
    gate    $a0

    .balign 32
accu_rva_body:
    mfc0    $s1,$9
accu_rva_mi:
    lw      $v0,8($t4)
    andi    $s4,$v0,8
    mfc0    $s2,$9
accu_rva_status:
    lw      $v1,16($t3)
    andi    $s5,$v1,1
    mfc0    $s3,$9
accu_rva_store:
    sw      $k0,16($t3)
    mfc0    $s7,$9
accu_rva_sync:
    sync
    mfc0    $k1,$9
accu_rva_readback:
    lw      $a0,16($t3)
    andi    $s6,$a0,0x80
    mfc0    $a2,$9
accu_rva_body_end:
    mtc0    $s0,$12
    nop
    nop
    nop

    sw      $t5,0($a1)
    sw      $t6,4($a1)
    sw      $t7,8($a1)
    sw      $t8,12($a1)
    sw      $a3,16($a1)
    sw      $t9,20($a1)
    sw      $s1,24($a1)
    sw      $s2,28($a1)
    sw      $s3,32($a1)
    sw      $s7,36($a1)
    sw      $k1,40($a1)
    sw      $a2,44($a1)
    sw      $v0,48($a1)
    sw      $v1,52($a1)
    sw      $a0,56($a1)
    sw      $s4,60($a1)
    sw      $s5,64($a1)
    sw      $s6,68($a1)
    move    $v0,$zero
.Lrva_return:
    ld      $s7,56($sp)
    ld      $s6,48($sp)
    ld      $s5,40($sp)
    ld      $s4,32($sp)
    ld      $s3,24($sp)
    ld      $s2,16($sp)
    ld      $s1,8($sp)
    ld      $s0,0($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32
accu_rva_cpu_end:

    .section .rodata.accu64.after_scopes.final.39.rsp_access_sham,"a",@progbits
    .globl accu_rva_shams, accu_rva_worker, accu_rva_worker_end
accu_rva_shams:
    or      $v0,$s4,$zero
    or      $v1,$s5,$zero
    or      $zero,$k0,$zero
    nop
    or      $a0,$s6,$zero
    .balign 8
accu_rva_worker:
    sw      $zero,0x380($zero)
1:  b       1b
     nop
accu_rva_worker_end:

    .section .rodata.accu64.after_scopes.final.40.rsp_status_issue,"a",@progbits
    .balign 4
    .globl accu_rsd_body, accu_rsd_body_end, accu_rsd_load_sham, accu_rsd_consumers, accu_rsd_consumers_end
accu_rsd_body:
    /* Replace only the fourteen RVA1 timed words. Its register export
       and the layout before and after this block are shared verbatim. */
    mfc0    $s1,$9                     /* SET_SIG0 opening, including the sham */
    sw      $k0,16($t3)                /* OR to $zero for the isolated load */
    sync                              /* NOP for the isolated load */
    mfc0    $s2,$9                     /* Load opening */
    lw      $v0,16($t3)                /* Same PC as RVA1's SP_STATUS load */
    andi    $v1,$v0,0x81               /* Three slots selected below */
    mfc0    $s7,$9
    nop
    mfc0    $k1,$9                     /* Common fixed end PC */
    andi    $a0,$v0,0x81               /* Verify the real load after the sample */
    nop
    nop
    nop
    mfc0    $a2,$9
accu_rsd_body_end:

accu_rsd_load_sham:
    or      $v0,$s5,$zero

accu_rsd_consumers:
    andi    $v1,$v0,0x81               /* Adjacent dependent */
    mfc0    $s7,$9
    nop

    andi    $v1,$s4,0x81               /* Adjacent independent */
    mfc0    $s7,$9
    nop

    andi    $a0,$s4,0x81               /* One independent issue slot */
    andi    $v1,$v0,0x81
    mfc0    $s7,$9

    mfc0    $s3,$9                     /* RVC1-style stamp before dependent use */
    andi    $v1,$v0,0x81
    mfc0    $s7,$9
accu_rsd_consumers_end:

    .section .rodata.accu64.after_scopes.final.41.rsp_status_spacing,"a",@progbits
    .balign 4
    .globl accu_rsb_body, accu_rsb_body_end, accu_rsb_store_sham
accu_rsb_body:
    mfc0    $s1,$9                     /* Opening before the route and offer */
    nop                              /* Branch to the warmed sled for a spaced visit */
    sw      $s6,16($t3)                /* Fixed store PC, including the branch delay slot */
    sync                              /* The sled returns here */
    mfc0    $s2,$9                     /* Load opening */
    lw      $v0,16($t3)
    mfc0    $s3,$9                     /* Return cut before any use of the value */
    andi    $v1,$v0,0x81
    mfc0    $s7,$9
    mfc0    $k1,$9
    andi    $a0,$v0,0x81
    nop
    nop
    mfc0    $a2,$9
accu_rsb_body_end:
accu_rsb_store_sham:
    or      $zero,$s6,$zero

    .balign 32
    .globl accu_rsb_sled, accu_rsb_sled_return, accu_rsb_sled_end
accu_rsb_sled:
    .rept 32
    nop
    .endr
accu_rsb_sled_return:
    b       accu_rsb_sled_return     /* Replaced with a branch to the fixed SYNC slot */
     nop
    .balign 32
accu_rsb_sled_end:

    .section .text.accu64.after_scopes.final.42.rsp_vector_phase_cpu,"ax",@progbits
    .balign 32
    .globl accu_rvp_cpu, accu_rvp_cpu_end, accu_rvp_release, accu_rvp_offer_a, accu_rvp_offer_b
    .globl accu_rvp_phase, accu_rvp_sled_end, accu_rvp_tap
    .globl accu_rvp_after_release, accu_rvp_wait, accu_rvp_tap_open
    .globl accu_rvp_warm_limit
accu_rvp_cpu:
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
    move    $s0,$a1
    lw      $s1,0($a0)
    lw      $s2,4($a0)
    lw      $s3,8($a0)
    lw      $s4,12($a0)
    lw      $s5,16($a0)
    lw      $s6,20($a0)
    lw      $s7,24($a0)
    lw      $fp,28($a0)
    lw      $k0,32($a0)              /* 0: late; 1: before release; 2: after release */

    li      $t0,ACCU_SCRATCH_BASE+FG_CODE_OFFSET
accu_rvp_warm_limit:
    addiu   $t1,$t0,FG_CODE_BYTES-32
1:  cache   0x14,0($t0)
    bne     $t0,$t1,1b
     addiu  $t0,$t0,32
    lui     $a0,0xa440
    mfc0    $v1,$9
    li      $a1,3000000
2:  mfc0    $t4,$9
    lw      $t0,16($a0)
    andi    $t0,$t0,0x3fe
    addiu   $t0,$t0,-190
    beqz    $t0,3f
     subu   $t1,$t4,$v1
    sltu    $t1,$t1,$a1
    bnez    $t1,2b
     nop
    b       .Lrvp_restore
     li     $v0,1
3:  mfc0    $t2,$9
    lw      $t0,16($a0)
    mfc0    $t5,$9
    andi    $t0,$t0,0x3fe
    addiu   $t0,$t0,-192
    beqz    $t0,4f
     subu   $t1,$t5,$v1
    move    $t4,$t2
    sltu    $t1,$t1,$a1
    bnez    $t1,3b
     nop
    b       .Lrvp_restore
     li     $v0,1

4:  sw      $zero,0($a0)
    sw      $zero,16($a0)
    sync
    mfc0    $t6,$9
    addiu   $t3,$k0,-1
    bnez    $t3,.Lrvp_release_gate
     addiu  $t3,$t5,224
    gate    $t3
    bal     .Lrvp_tap
     nop
.Lrvp_release_gate:
    addiu   $t3,$t5,RVD_RELEASE_AGE
    lui     $t2,0xa404
    .globl accu_rvp_release_command
accu_rvp_release_command:
    li      $k1,FG_RELEASE
    gate    $t3
accu_rvp_phase:
    b       accu_rvp_sled_end        /* Patched entry: 0, 2, 4 or 6 NOPs. */
     nop
    .rept 6
    nop
    .endr
accu_rvp_sled_end:
    mfc0    $t7,$9
accu_rvp_release:
    sw      $k1,16($t2)
    sync
    mfc0    $t8,$9
accu_rvp_after_release:
    addu    $s1,$s1,$t8
    addu    $s2,$s2,$t8
    addiu   $t3,$k0,-2
    bnez    $t3,.Lrvp_offers
     addu   $fp,$fp,$t8
    gate    $fp
    bal     .Lrvp_tap
     nop
.Lrvp_offers:
    gate    $s1
    mfc0    $t9,$9
accu_rvp_offer_a:
    sw      $s4,0($s3)
    mfc0    $v1,$9
    gate    $s2
    mfc0    $a0,$9
accu_rvp_offer_b:
    sw      $s6,0($s5)
    mfc0    $a1,$9

    bnez    $k0,.Lrvp_wait
     nop
    gate    $fp
    bal     .Lrvp_tap
     nop
.Lrvp_wait:
accu_rvp_wait:
    li      $t3,RVD_WAIT_AGE
    addu    $t3,$t3,$t8
    gate    $t3
    mfc0    $t3,$9
    sw      $t4,0($s0)
    sw      $t5,4($s0)
    sw      $t6,8($s0)
    sw      $t7,12($s0)
    sw      $t8,16($s0)
    sw      $t9,20($s0)
    sw      $v1,24($s0)
    sw      $a0,28($s0)
    sw      $a1,32($s0)
    sw      $a2,36($s0)
    sw      $a3,40($s0)
    sw      $v0,44($s0)
    sw      $t3,48($s0)
    sync
    move    $v0,$zero
.Lrvp_restore:
    ld      $ra,72($sp)
    ld      $fp,64($sp)
    ld      $s7,56($sp)
    ld      $s6,48($sp)
    ld      $s5,40($sp)
    ld      $s4,32($sp)
    ld      $s3,24($sp)
    ld      $s2,16($sp)
    ld      $s1,8($sp)
    ld      $s0,0($sp)
    jr      $ra
     addiu  $sp,$sp,80

    .balign 32
.Lrvp_tap:
accu_rvp_tap_open:
    mfc0    $a2,$9
accu_rvp_tap:
    lw      $v0,0($s7)
    mfc0    $a3,$9
    jr      $ra
     nop
    .org accu_rvp_cpu+FG_CODE_BYTES
accu_rvp_cpu_end:

    .section .rodata.accu64.after_scopes.final.42.rsp_vector_phase_worker,"a",@progbits
    .balign 8
    .globl accu_rvp_split, accu_rvp_split_end, accu_rvp_results_branch, accu_rvp_signal_branch
    .globl accu_rvp_marker_store, accu_rvp_loop_branch
accu_rvp_split:
    bnez    $4,1f
     nop
accu_rvp_results_branch:
    beqz    $3,accu_rvp_results_branch
     nop
accu_rvp_signal_branch:
    b       accu_rvp_signal_branch
     nop
1:
accu_rvp_marker_store:
    sw      $3,0x170($zero)
accu_rvp_loop_branch:
    b       accu_rvp_loop_branch
     or     $4,$zero,$zero
accu_rvp_split_end:

    .section .rodata.accu64.after_scopes.final.43.rsp_first_retirement,"a",@progbits
    .balign 8
    .globl accu_rfr_seed, accu_rfr_seed_end, accu_rfr_body, accu_rfr_body_end
    .globl accu_rfr_first, accu_rfr_later, accu_rfr_break
accu_rfr_seed:
    lui     $1,0x51ad
    ori     $1,$1,0x23c0
    or      $2,$zero,$zero
    sw      $1,0x360($zero)
    sw      $2,0x364($zero)
    break   0
    nop
accu_rfr_seed_end:

accu_rfr_body:
accu_rfr_first:
    sw      $1,0x170($zero)
    .rept 6
    addiu   $2,$2,1
    .endr
accu_rfr_later:
    sw      $1,0x170($zero)
    sw      $2,0x178($zero)
accu_rfr_break:
    break   0
    nop
accu_rfr_body_end:

    .section .rodata.accu64.after_scopes.final.46.rsp_halt_phase,"a",@progbits
    .balign 32
    .globl accu_hfp_route, accu_hfp_route_end, accu_hfp_halt_open, accu_hfp_halt_store
    .globl accu_hfp_observer_phase, accu_hfp_observer, accu_hfp_tap_call, accu_hfp_wait_jump
accu_hfp_route:
    .rept 16
    nop                              /* Entry selects 0–15 CPU NOPs. */
    .endr
accu_hfp_halt_open:
    mfc0    $t9,$9
accu_hfp_halt_store:
    sw      $s4,0($s3)
    sync
    mfc0    $v1,$9
accu_hfp_observer_phase:
    b       accu_hfp_observer
     nop
    .rept 8
    nop
    .endr
accu_hfp_observer:
accu_hfp_tap_call:
    bal     accu_hfp_observer        /* Patched to the common RVP tap. */
     nop
accu_hfp_wait_jump:
    b       accu_hfp_wait_jump       /* Patched to the common RVP wait. */
     nop
accu_hfp_route_end:
