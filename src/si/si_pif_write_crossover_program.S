#include "si_pif_write_crossover_layout.h"
#include "si_posted_read.h"

    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.4.si_pif_write_crossover,"a",@progbits
    .balign 32
    .globl pxr_image,pxr_store,pxr_poll,pxr_end
#include "si_serial_phase.inc"

    .macro pxr_offer_phase clocks
    srl     $t0,\clocks,1
    addu    $t0,$t0,$s4
    subu    $t0,$t0,$a2
    addiu   $t0,$t0,4-PXR_BANK_MARGIN
    sll     $t1,$t0,1
    addu    $t0,$t0,$t1
    sll     $t0,$t0,1
    li      $t1,PXR_BANK_PERIOD
    divu    $zero,$t0,$t1
    mfhi    $t0
    .endm

    /* Read consecutive guard words to follow the PIF background loop.
       A 31-period reply advances it one word. A 32/33-period reply
       skips one/two extra positions where interrupt entry was blocked.
       Encode each interval as 0, 01 or 011, newest position in bit 0.
       See docs/si.md and pif.sm5.asm, InterruptA through MainLoop.
       Neither branch below reissues a scored write. */
    .globl pxr_lead
pxr_lead:
.Lprime:
    move    $t5,$v1
    move    $t6,$zero             /* initially clean run length */
    move    $t7,$zero             /* blocked positions */
    move    $t8,$zero             /* intervals */
    lw      $s7,8($t9)
    or      $s7,$s7,$zero
    mfc0    $s4,$9
    sw      $s4,PXR_START($a0)
    li      $t0,SI_POSTED_GUARD
    bne     $s7,$t0,.Lbad
     nop
.Lstep:
    move    $t3,$s4
    lw      $s7,8($t9)
    or      $s7,$s7,$zero
    si_count_taps $s4,$s5,$s6
    li      $t0,SI_POSTED_GUARD
    bne     $s7,$t0,.Lbad
     subu   $t0,$s4,$t3
    /* VR4300 UM 6.3.3. The short VI line-edge displacement of
       either endpoint fits in two Count including quantization. */
    addiu   $t0,$t0,-(31*48-2)
    sltiu   $t1,$t0,5
    addiu   $t8,$t8,1
    addiu   $t6,$t6,1
    bnez    $t1,.Lmatch
     sll    $t7,$t7,1
    move    $t6,$zero
    addiu   $t0,$t0,-48
    sltiu   $t1,$t0,5
    bnez    $t1,.Lone
     nop
    addiu   $t0,$t0,-48
    sltiu   $t1,$t0,5
    beqz    $t1,.Loffgrid
     nop
    sll     $t7,$t7,1
    ori     $t7,$t7,1
.Lone:
    sll     $t7,$t7,1
    ori     $t7,$t7,1
.Lmatch:
    sltiu   $t0,$t4,32
    beqz    $t0,.Lsignature
     nop
    /* Short control. A specified distance after a block or a
       sufficiently long clean run excludes a double block. */
    sltiu   $t0,$t8,PXR_LIMIT
    beqz    $t0,.Llost
     sltu   $t0,$t6,$t5
    beqz    $t0,.Lcandidate
     nop
    beq     $t8,$t6,.Lstep
     nop
    bne     $t6,$t4,.Lstep
     nop
    b       .Lcandidate
     nop
.Lsignature:
    /* PXS1. Match either incoming bit path at the end of the
       exchange. An unavailable phase fails before the offer. */
    sltiu   $t0,$t8,PXS_LIMIT
    beqz    $t0,.Llost
     sltiu  $t0,$t8,28
    bnez    $t0,.Lstep
     sll    $t0,$t7,4
    srl     $t0,$t0,4
    beq     $t0,$t4,.Lcandidate
     nop
    bne     $t0,$t5,.Lalternate
     nop
.Lcandidate:
    /* SI_WR64B is at a4800010. The direct PIF word is bfc007c4. */
    andi    $t0,$s2,4
    beqz    $t0,.Loffer_bank
     nop
.Llocked:
    /* Keep both witnesses in register high halves until the
       terminal poll finishes. The original triplet remains intact. */
    dsll32  $t8,$t8,0
    dsll32  $t7,$t7,0
    dsll32  $s6,$s6,0
    dsrl32  $s6,$s6,0
    or      $s6,$s6,$t8
    dsll32  $s7,$s7,0
    dsrl32  $s7,$s7,0
    b       .Lresolved
     or     $s7,$s7,$t7

    /* PXS1 only. Immediately probe the next eligible background
       word before ACK. Keep the following 16 closes to distinguish
       deferring the write from deferring the subsequent read. */
.Lafter:
    li      $s0,0xbfc007c0
    addiu   $v0,$a0,PXR_RECOVERY
    li      $v1,17
    li      $s1,SI_POSTED_GUARD
.Lreadback:
    lw      $t2,8($s0)
    or      $t2,$t2,$zero
    mfc0    $t0,$9
    bne     $t2,$s1,.Lbad
     sw     $t0,0($v0)
    addiu   $v1,$v1,-1
    bnez    $v1,.Lreadback
     addiu  $v0,$v0,4
    b       .Lsave
     nop
.Loffgrid:
    si_save_count PXR_REFERENCE,$s4,$s5,$s6
    sw      $s7,PXR_GUARD($a0)
    sw      $t3,PXR_RECOVERY($a0)
    sw      $t8,PXR_STEPS($a0)
    sw      $t7,PXR_MASK($a0)
    b       .Lreturn
     li     $v0,PXR_OFF_GRID
.Llost:
    sw      $t8,PXR_STEPS($a0)
    b       .Lbad
     sw     $t7,PXR_MASK($a0)

.Loffer_bank:
    /* Choose a guard whose DMA store will open between
       refresh opportunities. Only acquisition can continue here.
       The guarded store and every subsequent observer stay fixed. */
    pxr_offer_phase $a1
    sltiu   $t1,$t0,PXR_BANK_PERIOD-2*PXR_BANK_MARGIN*PXR_BANK_SCALE
    bnez    $t1,.Llocked
     nop
    b       .Lstep
     nop
    .org pxr_lead+PXR_PREFIX

/* a0 = trace, a1 = offer stamp offset in CPU clocks, a2 = WR64B,
   a3 = stagger. The caller sets SI_DRAM and verifies ownership. */
pxr_image:
    addiu   $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    li      $t0,PWC_CODE-PXR_PREFIX
    addiu   $t1,$t0,pxr_end-pxr_lead
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop

    lui     $s0,0xa480
    lui     $s1,0xa430
    li      $t9,0xbfc007c0
    li      $s3,SI_POSTED_TAG
    beqz    $a2,.Lrest_time
     addiu  $s2,$t9,4
    addiu   $s2,$s0,16
    li      $s3,0x1fc007c0
.Lrest_time:
    mfc0    $t2,$9
.Lrest:
    mfc0    $t0,$9
    subu    $t0,$t0,$t2
    sltiu   $t0,$t0,PWC_REST
    bnez    $t0,.Lrest
     nop

    /* Observe a rising BANK edge on the forward visit and a falling
       edge on the return. Refresh stays enabled. The edge brackets
       the RI starting state before the PIF read supplies serial phase. */
    lui     $a2,0xa470
    lw      $t4,PXR_TARGET($a0)
    lw      $v1,PXR_OTHER($a0)
    mfc0    $t6,$9
    move    $t7,$t6
    lw      $t5,16($a2)
    srl     $t5,$t5,16
    andi    $t5,$t5,1
.Lbank:
    mfc0    $t0,$9
    lw      $t1,16($a2)
    srl     $t1,$t1,16
    andi    $t1,$t1,1
    mfc0    $t2,$9
    beq     $t1,$t5,.Lbank_next
     nop
    bne     $t1,$a3,.Lbank_done
     nop
.Lbank_next:
    move    $t5,$t1
    move    $t7,$t0
    /* Let RI service refresh between BANK observations. */
    .rept 32
    nop
    .endr
    subu    $t2,$t2,$t6
    sltiu   $t2,$t2,16384
    bnez    $t2,.Lbank
     nop
    b       .Lbad
     nop
.Lbank_done:
    sw      $t7,PXR_BANK($a0)
    sw      $t2,PXR_BANK+4($a0)
    sw      $t1,PXR_BANK+8($a0)
    subu    $a2,$t2,$t7
    srl     $a2,$a2,1
    addu    $a2,$a2,$t7

    /* Keep the original store and poll PCs. The last dependent
       guard read supplies the reference for the exact Count gate. */
    b       .Lprime_plan
     nop
    .org pxr_image+0x194
.Lresolved:
    subu    $t0,$s5,$s4
    addiu   $t0,$t0,-1
    addu    $t0,$t0,$a1
    srl     $v0,$t0,1
    addu    $v0,$v0,$s4
    bal     .Lgate
     andi   $v1,$t0,1

    si_count_taps $t4,$t5,$t6
pxr_store:
    sw      $s3,0($s2)
    si_count_taps $t7,$t8,$t9

    /* The reciprocal visit shifts the detector, keeping the write
       opening fixed. Each status and MI read has its own bracket. */
    beqz    $a3,.Lfirst
     nop
    /* One setup clock, thirteen branch/delay-slot pairs, one NOP. */
    li      $t0,12
1:  bnez    $t0,1b
     addiu  $t0,$t0,-1
    nop
.Lfirst:
    mfc0    $ra,$9
    lw      $a3,24($s0)
    /* Capture the early BUSY witness, then leave the register bus idle
       during service. The earliest graded direct and DMA edges are
       later than these offer-relative starts in both traversals. */
    srl     $t0,$s2,16
    ori     $t1,$zero,0xa480
    beq     $t0,$t1,.Lquiet
     li     $v0,1900
    li      $v0,640
.Lquiet:
    mfc0    $t0,$9
    subu    $t0,$t0,$t4
    sltu    $t0,$t0,$v0
    bnez    $t0,.Lquiet
     nop
    move    $s2,$zero
    move    $s3,$zero
    move    $a1,$zero
    move    $a2,$zero
    .balign 32
pxr_poll:
    mfc0    $t0,$9
    lw      $t1,24($s0)
    andi    $v0,$t1,3
    mfc0    $t2,$9
    lw      $t3,8($s1)
    or      $t3,$t3,$zero
    mfc0    $v1,$9
    bnez    $s3,.Lmi
     nop
    bnez    $v0,.Lbusy
     nop
    b       .Lmi
     subu   $s3,$t2,$s4
.Lbusy:
    subu    $s2,$t0,$s4
.Lmi:
    bnez    $a2,.Ldone_check
     andi   $v0,$t3,2
    beqz    $v0,.Lclear
     nop
    b       .Ldone_check
     subu   $a2,$v1,$s4
.Lclear:
    subu    $a1,$t2,$s4
.Ldone_check:
    beqz    $s3,.Ldeadline
     nop
    bnez    $a2,.Lpublish
     nop
.Ldeadline:
    subu    $v0,$v1,$t4
    sltiu   $v0,$v0,8192
    bnez    $v0,pxr_poll
     nop
.Lpublish:
    lw      $t0,PXR_TARGET($a0)
    sltiu   $t0,$t0,32
    beqz    $t0,.Lafter
     nop
.Lsave:
    dsrl32  $t0,$s6,0
    dsrl32  $t2,$s7,0
    sw      $t0,PXR_STEPS($a0)
    sw      $t2,PXR_MASK($a0)
    si_save_count PXR_REFERENCE,$s4,$s5,$s6
    si_save_count PXR_OFFER,$t4,$t5,$t6
    si_save_count PXR_CLOSE,$t7,$t8,$t9
    sw      $s7,PXR_GUARD($a0)
    sw      $a3,PXR_FIRST_STATUS($a0)
    sw      $ra,PXR_FIRST_LO($a0)
    sw      $s2,PXR_IDLE($a0)
    sw      $s3,PXR_IDLE+4($a0)
    sw      $a1,PXR_IRQ($a0)
    sw      $a2,PXR_IRQ+4($a0)
    sw      $t1,PXR_DONE_STATUS($a0)
    sw      $t3,PXR_DONE_MI($a0)
    b       .Lreturn
     move   $v0,$zero

.Lgate:
    si_gate_count .Lbad
.Lbad:
    li      $v0,1
.Lreturn:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    jr      $ra
     addiu  $sp,$sp,80

    /* Preload both signatures before the reference read. No trace
       memory accesses occur on the unmatched history path. */
.Lprime_plan:
    lw      $k0,PXS_ALT_TARGET($a0)
    lw      $k1,PXS_ALT_OTHER($a0)
    b       .Lprime
     nop

    /* Only targeted DMA visits have an alternate signature. If
       this guard precedes the primary, retain the original plan
       whenever its projected opening is safely inside the window. */
.Lalternate:
    beqz    $k0,.Lstep
     nop
    beq     $t0,$k0,1f
     nop
    bne     $t0,$k1,.Lstep
     nop
1:  lw      $v0,PXS_PRIMARY_TO_ALT($a0)
    beqz    $v0,2f
     addu   $v0,$v0,$a1
    pxr_offer_phase $v0
    addiu   $t0,$t0,-(8*PXR_BANK_SCALE)
    sltiu   $t0,$t0,PXR_BANK_PERIOD-2*(PXR_BANK_MARGIN+8)*PXR_BANK_SCALE
    bnez    $t0,.Lstep
     nop
2:  lw      $v0,PXS_ALT_CLOCKS($a0)
    pxr_offer_phase $v0
    sltiu   $t0,$t0,PXR_BANK_PERIOD-2*PXR_BANK_MARGIN*PXR_BANK_SCALE
    beqz    $t0,.Lstep
     nop
    move    $t4,$k0
    move    $t5,$k1
    sw      $t4,PXR_TARGET($a0)
    sw      $t5,PXR_OTHER($a0)
    b       .Llocked
     move   $a1,$v0
    .balign 32
pxr_end:
