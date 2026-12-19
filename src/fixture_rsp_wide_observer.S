#include "rdram_fixtures.h"
#include "rsp_wide_imem.h"

#define WIDE_OBSERVER_CODE (ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET + WIDE_OBSERVER_OFFSET)

    .section .rodata.accu64.after_timing.rsp_wide_observer,"a",@progbits
    .set noreorder
    .set noat
    .set mips3
    .balign 32
    .globl accu_wide_observer_count, accu_wide_refill_register, accu_wide_refill_store
    .globl accu_wide_refill_allocate, accu_wide_cadence_duration
    .globl accu_wide_single_cursor
accu_wide_observer_count:
    mfc0    $t8,$9
accu_wide_refill_register:
    or      $t8,$a1,$zero
accu_wide_refill_store:
    sw      $t8,WIDE_REFILL_LOG_DELTA($a1)
accu_wide_refill_allocate:
    sw      $t8,0($a1)               /* The sampler initializes t8 to zero. */
accu_wide_cadence_duration:
    subu    $t0,$t3,$gp              /* Count close minus Count open. */

accu_wide_single_cursor:
    lw      $t8,4($v0)              /* Independent SP_DRAM_ADDR visit. */

    .macro wide_sampler name, refill=0, trace=0, single=0, dense=0, history=0
    .balign 32
    .globl \name, \name\()_access, \name\()_end
/* a0 = result, a1 = read address, a2 = sample period, a3 = Count after beam edge. */
\name:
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
    sd      $gp,72($sp)
    li      $t0,WIDE_OBSERVER_CODE
    addiu   $t1,$t0,\name\()_end-\name
.Lwarm\@:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm\@
     nop
    .if \refill
    /* Populate known hot or same-index victim lines after the stack saves.
       Also warm the disjoint logging targets for every arm. */
    lw      $t0,84($a0)
    lw      $t1,88($a0)
    addiu   $t4,$a1,WIDE_REFILL_LOG_DELTA
    .if \single
    addiu   $t3,$t0,WIDE_SINGLE_LINES*WIDE_REFILL_STRIDE
    .else
    addiu   $t3,$t0,WIDE_REFILL_LINES*WIDE_REFILL_STRIDE
    .endif
.Lprime\@:
    .if !\single
    lw      $t2,0($t4)
    .endif
    lw      $t2,0($t0)
    beqz    $t1,.Ladvance\@
     xor    $t2,$t2,$t1
    sw      $t2,0($t0)
.Ladvance\@:
    addiu   $t4,$t4,WIDE_REFILL_STRIDE
    addiu   $t0,$t0,WIDE_REFILL_STRIDE
    bne     $t0,$t3,.Lprime\@
     nop
    sync
    .endif
    lui     $t0,0xa440
    li      $t7,WIDE_OBSERVER_BEAM_TIMEOUT
    mfc0    $t5,$9
    move    $t4,$t5
    addiu   $t3,$zero,-1
.Lbeam\@:
    mfc0    $t2,$9
    lw      $t1,16($t0)
    andi    $t6,$t1,0x3fe
    xori    $t6,$t6,WIDE_OBSERVER_LINE
    bnez    $t6,.Lbeam_next\@
     andi   $t6,$t3,0x3fe
    xori    $t6,$t6,WIDE_OBSERVER_LINE-2
    beqz    $t6,.Lbeam_found\@
     nop
.Lbeam_next\@:
    move    $t3,$t1
    move    $t4,$t2
    subu    $t6,$t2,$t5
    sltu    $t6,$t6,$t7
    bnez    $t6,.Lbeam\@
     nop
    b       .Lrestore\@
     nop
.Lbeam_found\@:
    mfc0    $t7,$9
    sw      $t3,68($a0)
    sw      $t1,72($a0)
    sw      $t4,76($a0)
    sw      $t7,80($a0)
    addu    $a3,$a3,$t7
    .if \refill
    mfc0    $t4,$28
    mfc0    $t5,$29
    cache   0x05,0($a1)
    nop
    nop
    nop
    mfc0    $t1,$28
    nop
    sw      $t1,104($a0)
    .if \single
    cache   0x05,(WIDE_SINGLE_LINES-1)*WIDE_REFILL_STRIDE($a1)
    .else
    cache   0x05,(WIDE_REFILL_LINES-1)*WIDE_REFILL_STRIDE($a1)
    .endif
    nop
    nop
    nop
    mfc0    $t1,$28
    nop
    sw      $t1,108($a0)
    mtc0    $t4,$28
    mtc0    $t5,$29
    nop
    nop
    nop
    .endif
    sync
    move    $s2,$a2                  /* Next scheduled read. */
    move    $s4,$zero                /* First positive Cause close. */
    move    $v1,$zero                /* First positive raw Cause. */
    move    $s5,$zero                /* Last BUSY read opening. */
    move    $s6,$zero                /* First idle read close after BUSY. */
    move    $s7,$zero                /* OR of raw slot values. */
    move    $fp,$zero                /* First read opening. */
    move    $gp,$zero                /* Last read opening. */
    move    $t3,$zero                /* Last read close. */
    move    $t5,$zero                /* Reads executed. */
    .if \history
    lw      $t7,56($a0)              /* Uncached predecessor address. */
    .else
    move    $t7,$zero                /* Maximum read-opening delay. */
    .endif
    move    $t8,$zero                /* Last raw slot value. */
    move    $t9,$zero                /* First raw slot value. */
    lui     $v0,0xa404
    .if \dense
    /* The selected fall-through distance is fixed before the HALT write.
       Two hot NOPs per step advance the aperture by one Count. */
    addiu   $t1,$s2,-WIDE_DENSE_PAD
    sll     $t1,$t1,3
    lui     $at,(WIDE_OBSERVER_CODE >> 16)
    ori     $at,$at,%lo(WIDE_OBSERVER_CODE + .Ldense_sled_end\@ - \name)
    .else
    xori    $t1,$a1,0x10
    xor     $t1,$t1,$v0
    sltiu   $t1,$t1,1
    sll     $t1,$t1,2               /* Track bit 2 only for SP_STATUS. */
    .endif
.Llaunch\@:
    mfc0    $t2,$9
    subu    $t2,$t2,$a3
    bltz    $t2,.Llaunch\@
     nop
    lw      $t6,16($t0)
    .if \dense
    subu    $at,$at,$t1
    .else
    move    $a3,$t1
    .endif
    ori     $t0,$zero,1             /* Clear HALT. */
    mfc0    $s0,$9
    sw      $t0,16($v0)
    sync
    mfc0    $s1,$9
    .if \history
    b       .Lpredecessor\@
    .else
    move    $s3,$s0
    .endif
    .if \single
    /* The release-to-demand loop is the same even if the DMA-off
       producer asserts its interrupt before the demand. */
    .if \dense
    jr      $at
     nop
    nop
    nop
    nop
.Ldense_resume\@:
    .else
.Lsingle_gate\@:
    mfc0    $t2,$9
    subu    $t4,$t2,$s0
    sltu    $t4,$t4,$s2
    bnez    $t4,.Lsingle_gate\@
     nop
    .endif
    mfc0    $s6,$9
    mfc0    $t9,$13
    mfc0    $gp,$9
\name\()_access:
    lw      $t8,0($a1)
    xori    $t8,$t8,WIDE_SINGLE_COOKIE
    mfc0    $t3,$9
    mfc0    $a3,$13
    mfc0    $a2,$9

    .if \history
    nop
    nop
    .else
    move    $s5,$t3
    move    $fp,$gp
    .endif
    move    $s7,$t8
    ori     $t5,$zero,1
    ori     $s2,$zero,WIDE_OBSERVER_WINDOW
    andi    $t0,$t9,0x400
    bnez    $t0,.Lsingle_pre\@
     nop
    move    $s3,$s6
    andi    $t0,$a3,0x400
    bnez    $t0,.Lsingle_post\@
     nop
    b       .Lgate\@
     move   $s3,$t3
.Lsingle_pre\@:
    move    $s4,$gp
    b       .Lgate\@
     move   $v1,$t9
.Lsingle_post\@:
    move    $s4,$a2
    move    $v1,$a3
    .endif
.Lgate\@:
    mfc0    $t2,$9
    mfc0    $t1,$13
    andi    $t0,$t1,0x400
    bnez    $t0,.Lasserted\@
     subu   $t4,$t2,$s0
    move    $s3,$t2
.Lslot\@:
    sltiu   $t0,$t4,WIDE_OBSERVER_WINDOW
    beqz    $t0,.Ldone\@
     sltu   $t0,$t4,$s2
    bnez    $t0,.Lgate\@
     nop

    .if !\single
    mfc0    $gp,$9
\name\()_access:
    lw      $t8,0($a1)
    mfc0    $t3,$9
    .if \refill
    .globl \name\()_log
\name\()_log:
    nop                            /* Patched only in the hot-store control. */
    addiu   $a1,$a1,WIDE_REFILL_STRIDE
    beqzl   $t5,4f
     move   $s5,$t3
4:  subu    $t0,$t3,$gp
    sltu    $t1,$s6,$t0
    bnezl   $t1,5f
     move   $s6,$t0
5:
    .endif

    beqzl   $t5,1f
     move   $fp,$gp
1:  beqzl   $t5,2f
     move   $t9,$t8
2:  addiu   $t5,$t5,1
    .if \refill
    addu    $s7,$s7,$t8
    .else
    or      $s7,$s7,$t8
    .endif
    subu    $t0,$gp,$s0
    subu    $t0,$t0,$s2
    sltu    $t1,$t7,$t0
    bnezl   $t1,3f
     move   $t7,$t0
3:
    .if !\refill
    and     $t4,$a3,$t8
    sll     $t4,$t4,29
    sra     $t4,$t4,31
    /* Keep the same slot schedule for busy and idle values. */
    xor     $t0,$gp,$s5
    and     $t0,$t0,$t4
    xor     $s5,$s5,$t0
    sltu    $t0,$zero,$s5
    sltu    $t1,$zero,$s6
    xori    $t1,$t1,1
    and     $t0,$t0,$t1
    subu    $t0,$zero,$t0
    and     $t0,$t0,$t3
    or      $s6,$s6,$t0
    nor     $t0,$zero,$t4
    and     $s6,$s6,$t0
    .endif
    .if \trace
    /* Append ten bits to a 192-bit register record. t0 holds opening
       lateness unless the delay slot selects the access duration. */
    addiu   $t2,$t5,-1
    bnez    $t2,.Ltrace_open\@
    .globl \name\()_pack_value
\name\()_pack_value:
     nop
    move    $v0,$zero
    move    $a3,$zero
    move    $at,$zero
.Ltrace_open\@:
    sltiu   $t2,$t0,(1 << WIDE_REFILL_TRACE_BITS)-1
    beqzl   $t2,6f
     ori    $t0,$zero,(1 << WIDE_REFILL_TRACE_BITS)-1
6:  dsrl32  $t2,$v0,32-WIDE_REFILL_TRACE_BITS
    dsll    $v0,$v0,WIDE_REFILL_TRACE_BITS
    or      $v0,$v0,$t0
    dsrl32  $t1,$a3,32-WIDE_REFILL_TRACE_BITS
    dsll    $a3,$a3,WIDE_REFILL_TRACE_BITS
    or      $a3,$a3,$t2
    dsll    $at,$at,WIDE_REFILL_TRACE_BITS
    or      $at,$at,$t1

    /* Use the same 19-line footprint as the 64-Count arm. Keep
       observing Cause until the original end of the window. */
    sltiu   $t2,$t5,WIDE_REFILL_TRACE_TAPS
    beqzl   $t2,.Lgate\@
     ori    $s2,$zero,WIDE_OBSERVER_WINDOW
    .endif
    b       .Lgate\@
     addu   $s2,$s2,$a2
    .endif

.Lasserted\@:
    bnez    $s4,.Lslot\@
     nop
    mfc0    $s4,$9
    b       .Lslot\@
     move   $v1,$t1

.Ldone\@:
    mfc0    $t0,$9
    .if \refill
    mfc0    $t1,$13
    mfc0    $t2,$9
    sw      $t0,92($a0)
    sw      $t1,96($a0)
    sw      $t2,100($a0)
    .endif
    sw      $s0,0($a0)
    sw      $s1,4($a0)
    sw      $s3,8($a0)
    sw      $s4,12($a0)
    sw      $v1,16($a0)
    sw      $s5,20($a0)
    sw      $s6,24($a0)
    sw      $fp,28($a0)
    sw      $gp,32($a0)
    sw      $t3,36($a0)
    sw      $s7,40($a0)
    sw      $t9,44($a0)
    sw      $t8,48($a0)
    sw      $t5,52($a0)
    sw      $t7,56($a0)
    sw      $t0,60($a0)
    sw      $t6,64($a0)
    .if \single
    sw      $t9,112($a0)
    sw      $s6,116($a0)
    sw      $a3,120($a0)
    sw      $a2,124($a0)
    .endif
    .if \trace
    bnez    $t5,.Ltrace_export\@
     nop
    move    $v0,$zero
    move    $a3,$zero
    move    $at,$zero
.Ltrace_export\@:
    sd      $at,168($a0)
    sd      $a3,176($a0)
    sd      $v0,184($a0)
    .endif
.Lrestore\@:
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
    jr      $ra
     addiu  $sp,$sp,80
    .if \dense
    .balign 32
    .rept 2 * (WIDE_DENSE_LAST - WIDE_DENSE_PAD)
    nop
    .endr
.Ldense_sled_end\@:
    b       .Ldense_resume\@
     nop
    .endif
    .if \history
.Lpredecessor\@:
    addiu   $t0,$s2,-WIDE_PREDECESSOR_LEAD
    move    $s3,$s0
.Lpredecessor_gate\@:
    mfc0    $t2,$9
    subu    $t4,$t2,$s0
    sltu    $t4,$t4,$t0
    bnez    $t4,.Lpredecessor_gate\@
     nop
    /* Retain the two clocks and value in otherwise unused single-read
       fields. There is no memory traffic between this read and the demand. */
    mfc0    $s5,$9
    lw      $t7,0($t7)
    xori    $t7,$t7,WIDE_SINGLE_COOKIE
    mfc0    $fp,$9
    b       .Lsingle_gate\@
     nop
    .endif
    .balign 32
\name\()_end:

    .endm

    wide_sampler accu_wide_observer
    wide_sampler accu_wide_refill, 1
    wide_sampler accu_wide_cadence, 1, 1
    wide_sampler accu_wide_single, 1, 0, 1

    .section .rodata.accu64.after_scopes.final.3.wis_dense,"a",@progbits
    wide_sampler accu_wide_dense, 1, 0, 1, 1

    .section .rodata.accu64.after_scopes.final.3.wide_predecessor,"a",@progbits
    wide_sampler accu_wide_predecessor, 1, 0, 1, 0, 1

    .section .rodata.accu64.after_scopes.final.3.wide_arbiter,"a",@progbits
    .balign 32
    .globl accu_wide_arbiter, accu_wide_arbiter_access, accu_wide_arbiter_end
    .macro arb_wait deadline
.Larb_wait\@:
    mfc0    $t4,$9
    subu    $t4,$t4,\deadline
    bltz    $t4,.Larb_wait\@
     nop
    .endm

    .macro arb_tag offset
    mfc0    $v0,$28
    mfc0    $v1,$29
    cache   0x05,0($a3)
    nop
    nop
    nop
    mfc0    $t4,$28
    nop
    mtc0    $v0,$28
    mtc0    $v1,$29
    nop
    nop
    nop
    sw      $t4,\offset($a0)
    .endm

/* a0 = sample, a1 = demand/tap, a2 = AI enable lead, a3 = cached victim. */
accu_wide_arbiter:
    addiu   $sp,$sp,-96
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $ra,64($sp)
    sd      $fp,72($sp)
    sd      $gp,80($sp)
    bal     1f
     nop
1:  addiu   $t0,$ra,accu_wide_arbiter-1b
    addiu   $t1,$ra,accu_wide_arbiter_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    /* Prime after stack writes and retain both tags inside the sampler. */
    lw      $fp,72($a0)             /* PCM address. */
    lw      $gp,76($a0)             /* Whether to issue both LEN stores. */
    lw      $t2,0($a3)
    arb_tag 56
    /* Keep stores to the result buffer out of the scored aperture. */
    lui     $v0,0xa440
    lui     $t6,0xa450
    lui     $t5,0xa404
    ori     $t7,$zero,1
    li      $v1,WIDE_OBSERVER_BEAM_TIMEOUT
    addiu   $t9,$zero,-1
    mfc0    $t8,$9
    move    $s0,$t8
.Larb_beam:
    mfc0    $t0,$9
    lw      $t1,16($v0)
    andi    $t2,$t1,0x3fe
    xori    $t2,$t2,WIDE_OBSERVER_LINE
    bnez    $t2,.Larb_next
     andi   $t2,$t9,0x3fe
    xori    $t2,$t2,WIDE_OBSERVER_LINE-2
    beqz    $t2,.Larb_edge
     nop
.Larb_next:
    move    $t9,$t1
    move    $s0,$t0
    subu    $t2,$t0,$t8
    sltu    $t2,$t2,$v1
    bnez    $t2,.Larb_beam
     nop
    b       .Larb_return
     nop
.Larb_edge:
    mfc0    $s1,$9
    sw      $t1,4($a0)
    sw      $zero,0($v0)            /* Stop scanout after the matched edge. */
    sync
    addiu   $t8,$s1,WIDE_ARBITER_RELEASE
    addiu   $s6,$t8,WIDE_ARBITER_DEMAND
    beqz    $a2,.Larb_release
     subu   $t2,$s6,$a2
    arb_wait $t2
    bal     .Larb_offer
     nop
.Larb_release:
    arb_wait $t8
    mfc0    $s2,$9
    sw      $t7,16($t5)             /* Clear RSP HALT. */
    sync
    mfc0    $s3,$9

    arb_wait $s6
    mfc0    $t0,$9
accu_wide_arbiter_access:
    lw      $t2,0($a1)
    xori    $t2,$t2,WIDE_SINGLE_COOKIE
    mfc0    $t1,$9
    bnez    $a2,.Larb_after_offer
     nop
    bal     .Larb_offer             /* Non-overlap control offers after access. */
     nop
.Larb_after_offer:
    move    $s6,$s2
    addiu   $t8,$s2,4096
.Larb_irq:
    mfc0    $v0,$9
    mfc0    $t5,$13
    andi    $t3,$t5,0x400
    bnez    $t3,.Larb_asserted
     subu   $t4,$v0,$t8
    bltz    $t4,.Larb_irq
     move   $s6,$v0
    b       .Larb_save
     move   $s7,$zero
.Larb_asserted:
    mfc0    $s7,$9
.Larb_save:
    sw      $t9,0($a0)
    sw      $t1,36($a0)
    sw      $s0,8($a0)
    sw      $s1,12($a0)
    sw      $s2,16($a0)
    sw      $s3,20($a0)
    sw      $s4,24($a0)
    sw      $fp,28($a0)
    sw      $t0,32($a0)
    sw      $t2,40($a0)
    sw      $s6,44($a0)
    sw      $s7,48($a0)
    sw      $t5,52($a0)
    sw      $gp,64($a0)
    sw      $s5,68($a0)
    arb_tag 60
.Larb_return:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $ra,64($sp)
    ld      $fp,72($sp)
    ld      $gp,80($sp)
    jr      $ra
     addiu  $sp,$sp,96
.Larb_offer:
    sw      $fp,0($t6)
    ori     $t4,$zero,WIDE_ARBITER_PCM_BYTES
    beqz    $gp,.Larb_second
     mfc0   $s4,$9
    sw      $t4,4($t6)
.Larb_second:
    sync
    mfc0    $fp,$9
    li      $t3,WIDE_ARBITER_NEXT_ADDR
    sw      $t3,0($t6)
    ori     $t4,$zero,WIDE_ARBITER_NEXT_BYTES
    beqz    $gp,.Larb_offer_close
     mfc0   $gp,$9
    .globl accu_wide_arbiter_queue
accu_wide_arbiter_queue:
    sw      $t4,4($t6)
.Larb_offer_close:
    sync
    mfc0    $s5,$9
    jr      $ra
     nop
.Larb_last_word:
    .if (.Larb_last_word - accu_wide_arbiter) > 0x1000
    .error "AI/SP arbiter sampler exceeds the scratch code slot"
    .endif
    .balign 32
accu_wide_arbiter_end:

    .section .rodata.accu64.after_scopes.final.3.sp_row_sampler,"a",@progbits
    .balign 32
    .globl accu_wide_row, accu_wide_row_access, accu_wide_row_end
/* a0 = sample, a1 = cached demand, a2 = scheduled age, a3 = clean victim. */
accu_wide_row:
    addiu   $sp,$sp,-96
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $ra,64($sp)
    sd      $gp,72($sp)
    sd      $fp,80($sp)
    bal     1f
     nop
1:  addiu   $t0,$ra,accu_wide_row-1b
    addiu   $t1,$ra,accu_wide_row_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    lw      $t2,0($a3)
    arb_tag 64
    lw      $t6,72($a0)             /* KSEG1 prime in the demand's page. */

    lui     $t5,0xa404
    lui     $v0,0xa440
    li      $v1,WIDE_OBSERVER_BEAM_TIMEOUT
    addiu   $t9,$zero,-1
    mfc0    $t8,$9
    move    $s0,$t8
.Lrow_beam:
    mfc0    $t0,$9
    lw      $t1,16($v0)
    andi    $t2,$t1,0x3fe
    xori    $t2,$t2,WIDE_OBSERVER_LINE
    bnez    $t2,.Lrow_next
     andi   $t2,$t9,0x3fe
    xori    $t2,$t2,WIDE_OBSERVER_LINE-2
    beqz    $t2,.Lrow_edge
     nop
.Lrow_next:
    move    $t9,$t1
    move    $s0,$t0
    subu    $t2,$t0,$t8
    sltu    $t2,$t2,$v1
    bnez    $t2,.Lrow_beam
     nop
    b       .Lrow_return
     nop
.Lrow_edge:
    mfc0    $s1,$9
    sw      $t1,4($a0)
    sw      $zero,0($v0)
    sync
    addiu   $t8,$s1,WIDE_ROW_PRIME_GATE
    arb_wait $t8
    mfc0    $s2,$9
    lw      $gp,0($t6)
    xori    $gp,$gp,WIDE_SINGLE_COOKIE
    mfc0    $s3,$9

    /* Release immediately after priming. Until the demand, only the RSP
       can issue an RDRAM request. Poll its completion via CP0 Cause. */
    mfc0    $fp,$13
    ori     $t7,$zero,1
    mfc0    $s4,$9
    sw      $t7,16($t5)
    sync
    mfc0    $s5,$9
    move    $s6,$s4
    addiu   $t8,$s4,512
.Lrow_wait_irq:
    mfc0    $v0,$9
    mfc0    $v1,$13
    andi    $t3,$v1,0x400
    bnez    $t3,.Lrow_irq
     subu   $t4,$v0,$t8
    bltz    $t4,.Lrow_wait_irq
     move   $s6,$v0
    b       .Lrow_save
     move   $s7,$zero
.Lrow_irq:
    mfc0    $s7,$9
    addu    $t8,$s3,$a2
    arb_wait $t8
    .balign 32
    mfc0    $t0,$9
accu_wide_row_access:
    lw      $t2,0($a1)
    xori    $t2,$t2,WIDE_SINGLE_COOKIE
    mfc0    $t1,$9
.Lrow_save:
    sw      $t9,0($a0)
    sw      $s0,8($a0)
    sw      $s1,12($a0)
    sw      $s2,16($a0)
    sw      $s3,20($a0)
    sw      $s4,24($a0)
    sw      $s5,28($a0)
    sw      $s6,32($a0)
    sw      $s7,36($a0)
    sw      $t0,40($a0)
    sw      $t1,44($a0)
    sw      $gp,48($a0)
    sw      $t2,52($a0)
    sw      $fp,56($a0)
    sw      $v1,60($a0)
    arb_tag 68
.Lrow_return:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $ra,64($sp)
    ld      $gp,72($sp)
    ld      $fp,80($sp)
    jr      $ra
     addiu  $sp,$sp,96
    .balign 32
accu_wide_row_end:
