#include "si_upload_store_layout.h"
#include "si_posted_read.h"
#include "si_serial_phase.inc"
#include "si_completion_edge.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.3.si_upload_store,"a",@progbits
    .balign 32
    .globl puc_image, puc_end, puc_store, puc_read, puc_guard, puc_read_exit,puc_post

    .macro puc_taps first,middle,last
    mfc0    \first,$9
    nop
    nop
    mfc0    \middle,$9
    nop
    nop
    mfc0    \last,$9
    .endm

    .macro puc_save offset,first,middle,last
    sw      \first,\offset($a0)
    sw      \middle,\offset+4($a0)
    sw      \last,\offset+8($a0)
    .endm

/* a0 is the fixed cached trace, a1 adds a dwell after the first possible
   store phase, a2 packs a BANK-to-guard dwell above the Count phase
   and the SW enable bit, and a3 gives the dependent read age
   (zero for write-only). */
puc_image:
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
    sd      $fp,72($sp)
    move    $s7,$a1
    move    $fp,$a2
    move    $s6,$a3
    li      $t0,PUC_CODE
    addiu   $t1,$t0,puc_end-puc_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    move    $t0,$a0
    addiu   $t1,$a0,PUC_TRACE_BYTES
1:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,1b
     nop
    lui     $s0,0xa480
    lui     $s1,0xa430
    li      $s2,0xbfc007c0
    lw      $t0,24($s0)
    lw      $t1,8($s1)
    sw      $t0,PUC_PRE_STATUS($a0)
    sw      $t1,PUC_PRE_MI($a0)
    /* The owner test can leave SI's sticky DMA error set. C checks
       that it survives the visit, independently of busy and IRQ. */
    andi    $t0,$t0,0x1003
    andi    $t1,$t1,2
    or      $t0,$t0,$t1
    bnez    $t0,.Lbad
     mfc0   $t3,$9
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t3
    sltiu   $t0,$t0,PWC_REST
    bnez    $t0,1b
     nop

    /* Give the settled SW and its retirement a quiet refresh phase.
       The early arms keep their existing predecessor schedule. Take
       the BANK bracket before the PIF guard supplies serial phase. */
    xori    $t0,$s7,PUC_SETTLED
    bnez    $t0,.Lguard
     srl    $v0,$fp,PUC_BANK_DWELL_SHIFT
    lui     $t3,0xa470
    mfc0    $t4,$9
    mfc0    $t5,$9
    lw      $t6,16($t3)
.Lbank:
    mfc0    $t0,$9
    lw      $t1,16($t3)
    mfc0    $t2,$9
    xor     $t7,$t1,$t6
    srl     $t7,$t7,16
    andi    $t7,$t7,1
    bnez    $t7,.Lbank_found
     nop
    subu    $t7,$t2,$t4
    sltiu   $t7,$t7,16384
    bnez    $t7,.Lbank
     move   $t5,$t0
    b       .Lbad
     nop
.Lbank_found:
    sw      $t5,PUC_BANK_LO($a0)
    sw      $t2,PUC_BANK_HI($a0)
    sw      $t1,PUC_BANK_WORD($a0)
    addu    $t2,$t2,$v0
.Lbank_delay:
    mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,.Lbank_delay
     nop
.Lguard:
puc_guard:
    /* PWC1's quiet guard LW/use sets the serial origin and Count
       half (VR4300 UM §§6.3.3 and 12.5.4). */
    lw      $t3,8($s2)
    or      $t3,$t3,$zero
    puc_taps $s3,$t1,$t2
.Lguard_ready:
    puc_save PUC_REF,$s3,$t1,$t2
    sw      $t3,PUC_REF_VALUE($a0)
    subu    $s4,$t1,$s3
    addiu   $s4,$s4,-1
    addiu   $v0,$s3,PWC_UPLOAD_AT
    move    $v1,$s4
    li      $t3,0x1fc007c0
    bal     .Lgate
     nop
    puc_taps $s5,$t1,$t2
    sw      $t3,16($s0)
    puc_save PUC_UPLOAD,$s5,$t1,$t2
    move    $a1,$s5
    bal     .Ledges
     addiu  $a2,$a0,PUC_UPLOAD_EDGES

    mfc0    $t0,$9
    sw      $zero,24($s0)
    sync
    lw      $t1,24($s0)
    lw      $t2,8($s1)
    mfc0    $t3,$9
    sw      $t0,PUC_ACK($a0)
    sw      $t3,PUC_ACK+4($a0)
    sw      $t1,PUC_ACK+8($a0)
    sw      $t2,PUC_ACK+12($a0)
    andi    $t1,$t1,0x1003
    andi    $t2,$t2,2
    or      $t1,$t1,$t2
    bnez    $t1,.Lbad
     sync

    /* Round up to the first reachable serial phase after ACK and
       its trace stores. Then add a whole-period dwell. */
    mfc0    $t0,$9
    subu    $t0,$t0,$s3
    ori     $t1,$zero,PUC_EPOCH
    divu    $zero,$t0,$t1
    mfhi    $t1
    subu    $t0,$t0,$t1
    addu    $v0,$s3,$t0
    andi    $t1,$fp,0xfffe
    addu    $v0,$v0,$t1
    mfc0    $t1,$9
    addiu   $t1,$t1,24
1:  subu    $t2,$v0,$t1
    bgez    $t2,2f
     nop
    b       1b
     addiu  $v0,$v0,PUC_EPOCH
2:  addu    $v0,$v0,$s7
    move    $v1,$s4
    andi    $t3,$fp,1
    li      $s7,SI_POSTED_TAG
    bal     .Lgate
     nop
    puc_taps $t4,$t5,$t6
    bnel    $t3,$zero,1f
puc_store:
     sw     $s7,4($s2)
1:  puc_taps $t7,$t8,$t9
    beqz    $s6,.Lwrite_only
     nop

    /* The read arm issues no MMIO or trace stores after its SW and
       before the dependent-use close. The no-store arm annuls the SW. */
    addu    $v0,$t4,$s6
    subu    $v1,$t5,$t4
    bal     .Lgate
     addiu  $v1,$v1,-1
    puc_taps $a1,$a2,$a3
puc_read:
    lw      $s6,4($s2)
    or      $s6,$s6,$zero
    puc_taps $s3,$s4,$s5
    puc_save PUC_READ_OPEN,$a1,$a2,$a3
    puc_save PUC_READ_CLOSE,$s3,$s4,$s5
    sw      $s6,PUC_READ_VALUE($a0)
    puc_save PUC_OPEN,$t4,$t5,$t6
    puc_save PUC_CLOSE,$t7,$t8,$t9
puc_read_exit:
    b       .Lpost
     nop
.Lwrite_only:
    puc_save PUC_OPEN,$t4,$t5,$t6
    puc_save PUC_CLOSE,$t7,$t8,$t9
    move    $a1,$t4
    bal     .Ledges
     addiu  $a2,$a0,PUC_STORE_EDGES
.Lpost:
puc_post:
    lw      $t0,24($s0)
    lw      $t1,8($s1)
    sw      $t0,PUC_POST_STATUS($a0)
    sw      $t1,PUC_POST_MI($a0)
    b       .Lreturn
     move   $v0,$zero

/* Independently bracket both endpoints. Stores to the report occur
   after the final observation. The caller provides the offer Count. */
.Ledges:
    si_completion_edges .Lbad

.Lgate:
    si_gate_count .Lbad

.Lbad:
    addiu   $v0,$zero,1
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
    ld      $fp,72($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32
puc_end:

    /* These branches replace code outside the upload, SW and LW
       apertures. Compact installs only the recovery branch. */
    .globl pui_guard_patch,pui_recovery_patch,pui_store_patch,pui_image,pui_end,pui_compact
pui_guard_patch:
    .word 0x10000000 | (((PUI_CODE-PUC_CODE-(puc_guard-puc_image)-4)/4) & 0xffff)
    nop
pui_recovery_patch:
    .word 0x10000000 | (((PUI_CODE-PUC_CODE+(.Lpui_recover-pui_image)-(puc_read_exit-puc_image)-4)/4) & 0xffff)
pui_store_patch:
    .word 0x10000000 | (((PUI_CODE-PUC_CODE+(.Lpui_store_recover-pui_image)-(puc_post-puc_image)-4)/4) & 0xffff)
    nop

    .balign 32
pui_image:
    b       .Lpui_warm
     move   $t4,$zero
pui_compact:
    li      $t4,1
.Lpui_warm:
    li      $t0,PUI_CODE
    addiu   $t1,$t0,pui_end-pui_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    addiu   $t0,$a0,PUC_TRACE_BYTES
    addiu   $t1,$a0,PUI_TRACE_BYTES
1:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,1b
     nop
    bnez    $t4,.Lpui_compact_enter
     nop
    lw      $a1,PUI_TARGET($a0)
    lw      $a2,PUI_ALTERNATE($a0)
    lw      $a3,PUI_PERIOD_Q8($a0)
    li      $t7,SI_POSTED_GUARD
    move    $t5,$zero             /* cumulative background history */
    move    $t6,$zero             /* bounded number of guard closes */
    move    $s4,$zero             /* successive on-grid intervals */
    move    $s5,$zero             /* cadence breaks before selection */
    move    $v0,$zero             /* matching histories */
    move    $v1,$zero             /* latest matching projected phase */
    lw      $t3,8($s2)
    or      $t3,$t3,$zero
    mfc0    $s3,$9
    bne     $t3,$t7,.Lpui_bad
     sw     $s3,PUI_START($a0)
.Lpui_step:
    move    $t4,$s3
    lw      $t3,8($s2)
    or      $t3,$t3,$zero
    si_count_taps $s3,$t1,$t2
    bne     $t3,$t7,.Lpui_bad
     addiu  $t6,$t6,1
    sltiu   $t0,$t6,PUI_LIMIT
    beqz    $t0,.Lpui_missing
     subu   $t0,$s3,$t4
    /* PXS1's 31/32/33-period intervals record every blocked word,
       including advance during a two-word interrupt deferral. */
    addiu   $t0,$t0,-(31*PUC_EPOCH-2)
    sltiu   $t8,$t0,5
    bnez    $t8,.Lpui_match
     sll    $t5,$t5,1
    addiu   $t0,$t0,-PUC_EPOCH
    sltiu   $t8,$t0,5
    bnez    $t8,.Lpui_one
     nop
    addiu   $t0,$t0,-PUC_EPOCH
    sltiu   $t8,$t0,5
    beqz    $t8,.Lpui_off_grid
     nop
    sll     $t5,$t5,1
    ori     $t5,$t5,1
.Lpui_one:
    sll     $t5,$t5,1
    ori     $t5,$t5,1
.Lpui_match:
    addiu   $s4,$s4,1
    sltiu   $t0,$s4,28
    bnez    $t0,.Lpui_step
     sll    $t8,$t5,4
    srl     $t8,$t8,4
    beq     $t8,$a1,.Lpui_bank
     nop
    bne     $t8,$a2,.Lpui_step
     nop
.Lpui_bank:
    /* Use the pre-BANK projection only to aim. C independently
       localizes the acquired visit using the post-visit bracket. */
    addiu   $v0,$v0,1
    lw      $t0,PUC_BANK_LO($a0)
    lw      $t8,PUC_BANK_HI($a0)
    subu    $t8,$t8,$t0
    srl     $t8,$t8,1
    addu    $t0,$t0,$t8
    subu    $t0,$s3,$t0
    dsll    $t0,$t0,8
    ddivu   $zero,$t0,$a3
    mfhi    $t8
    srl     $v1,$t8,8
    li      $t0,PUI_GUARD_MIN*256
    subu    $t8,$t8,$t0
    li      $t0,(PUI_GUARD_MAX-PUI_GUARD_MIN)*256
    sltu    $t0,$t8,$t0
    beqz    $t0,.Lpui_step
     nop
    sw      $t4,PUI_PREVIOUS($a0)
    sw      $t5,PUI_HISTORY($a0)
    sw      $t6,PUI_STEPS($a0)
    sw      $s5,PUI_BREAKS($a0)
    sw      $v0,PUI_HITS($a0)
    sw      $v1,PUI_LAST_PHASE($a0)
    .word 0x08000000 | (((PUC_CODE+(.Lguard_ready-puc_image))/4) & 0x03ffffff)
     nop
.Lpui_off_grid:
    move    $t5,$zero
    move    $s4,$zero
    b       .Lpui_step
     addiu  $s5,$s5,1
.Lpui_bad:
    li      $t0,1
    b       .Lpui_fail
     nop
.Lpui_missing:
    li      $t0,PUI_MISSING
.Lpui_fail:
    sw      $s3,PUC_REF($a0)
    sw      $t4,PUI_PREVIOUS($a0)
    sw      $t5,PUI_HISTORY($a0)
    sw      $t6,PUI_STEPS($a0)
    sw      $s5,PUI_BREAKS($a0)
    sw      $v0,PUI_HITS($a0)
    sw      $v1,PUI_LAST_PHASE($a0)
    .word 0x08000000 | (((PUC_CODE+(.Lreturn-puc_image))/4) & 0x03ffffff)
     move   $v0,$t0
.Lpui_compact_enter:
    j       PUC_CODE
     nop
.Lpui_store_recover:
    b       .Lpui_guards
     li     $v1,1
.Lpui_recover:
    /* The original read's final dependent Count taps and trace
       stores have retired. Reuse the same guard word each time. */
    move    $v1,$zero
.Lpui_guards:
    addiu   $a1,$a0,PUI_RECOVERY
    ori     $a2,$zero,PUI_READS
1:  lw      $t3,8($s2)
    or      $t3,$t3,$zero
    si_count_taps $t0,$t1,$t2
    sw      $t0,0($a1)
    sw      $t1,4($a1)
    sw      $t2,8($a1)
    sw      $t3,12($a1)
    addiu   $a2,$a2,-1
    bnez    $a2,1b
     addiu  $a1,$a1,16
    bnez    $v1,.Lpui_store_post
     nop
    .word 0x08000000 | (((PUC_CODE+(.Lpost-puc_image))/4) & 0x03ffffff)
     nop
.Lpui_store_post:
    lw      $t0,24($s0)
    lw      $t1,8($s1)
    .word 0x08000000 | (((PUC_CODE+(.Lpost-puc_image)+8)/4) & 0x03ffffff)
     nop
    .balign 32
pui_end:
    .set pop
