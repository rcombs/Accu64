#include "sysad_read_write_layout.h"
#include "cpu/count_phase_gate.inc"

    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_srw_image, accu_srw_end, accu_srw_store
    .globl accu_srw_early, accu_srw_late, accu_srw_ops
    .globl accu_srf_image, accu_srf_end, accu_srf_store, accu_srf_early, accu_srf_late
    .globl accu_srf_doubleword, accu_srf_store_doubleword
    .globl accu_srf_witness_address, accu_srf_sp_address, accu_srf_ram_address
    .globl accu_srv_image, accu_srv_end, accu_srv_store, accu_srv_early, accu_srv_late
    .globl accu_srv_witness_address, accu_srv_peer_address
    .globl accu_srv_prime_address, accu_srv_own_prime
    .globl accu_srv_intr_address, accu_srv_mask_address, accu_srv_ri_address
    .globl accu_srv_return, accu_srp_audit, accu_srp_audit_end
    .globl accu_srx_image, accu_srx_end, accu_srx_store, accu_srx_early, accu_srx_late
    .globl accu_srx_first, accu_srx_post, accu_srx_fpr_read
    .globl accu_srh_read_base, accu_srh_read_waw, accu_srh_use_waw
    .globl accu_srh_store_data, accu_srh_store_base
    .globl accu_srd_image, accu_srd_end, accu_srd_demand, accu_srd_close, accu_srd_record
    .globl accu_srd_allocate, accu_srd_use
    .globl accu_srq_image, accu_srq_end, accu_srq_demand, accu_srq_close, accu_srq_record
    .globl accu_srq_witness_address, accu_srq_prime_address, accu_srq_return
    .globl accu_sri_image, accu_sri_end, accu_sri_demand, accu_sri_close, accu_sri_record
    .globl accu_sri_witness_address, accu_sri_prime_address, accu_sri_return
    .globl accu_sri_target, accu_sri_resume, accu_sri_launch

    .macro srw_stamp first,second,third
    mfc0    \first,$9
    nop
    nop
    mfc0    \second,$9
    nop
    nop
    mfc0    \third,$9
    .endm

    .macro srw_image image,end,store,early,late,fill=0,victim=0,base=SRW_CODE,opening=SRW_OPEN_OFF,width=0,release=0,settle=0,fetch=0,reply=0,compete=0
\image:
    lw      $a3,SRW_PHASE($a0)
    lw      $a1,SRW_SINK($a0)
    lw      $a2,SRW_FIRST($a0)
    li      $v1,SRW_PATTERN
    .if \fetch
accu_sri_witness_address:
    .elseif \settle
accu_srq_witness_address:
    .elseif \victim
accu_srv_witness_address:
    .elseif \fill && (\width == 0) && !\release && !\compete
accu_srf_witness_address:
    .endif
    lui     $v0,0xa430
    ori     $v0,$v0,4
    /* Pin the live cache lines written before entering the timed body. */
    lw      $zero,SRW_PRIME($a0)
    lw      $zero,SRW_BANK+8($a0)
    lw      $zero,SRW_SEEDS($a0)
    .if \compete
    lw      $zero,SRC_LAUNCH($a0)
    lw      $zero,SRC_ORDERED+4($a0)
    .endif
    .if \width
    sdc1    $f0,SRX_SAVED_FPR($a0)
    dmtc1   $zero,$f0
    .endif

    li      $t0,\base
    addiu   $t1,$t0,\end-\image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    .if \fill
    /* Retire any dirty line at the demand index before the BANK anchor.
       A timing arm starts either invalid or with one clean seeded line. */
    .if \width
    move    $t0,$a2
    .else
    li      $t0,SRF_LINE
    .endif
    cache   0x01,0($t0)
    lw      $t1,SRF_CACHE_HIT($a0)
    .if \victim
    li      $t2,SRV_VICTIM
    beqz    $t1,.Lmark\@
     li     $t4,SRV_HIT
    bne     $t1,$t4,.Lprime_cache\@
     nop
    move    $t2,$t0
.Lprime_cache\@:
    lw      $t3,0($t2)
    li      $t4,SRV_DIRTY
    bne     $t1,$t4,.Lmark\@
     or     $t3,$t3,$zero
    sw      $t3,0($t2)
.Lmark\@:
    /* Clean and dirty retain identical cached data. An uncached
       marker distinguishes backing before and after replacement. */
    li      $t4,SRV_VICTIM_BUS
    li      $t3,SRV_MARKER
    sw      $t3,0($t4)
    lw      $t3,0($t4)
    sw      $t3,SRV_BACKING($a0)
    beqz    $t1,.Lvictim_checked\@
     move   $t3,$zero
    lw      $t3,0($t2)
.Lvictim_checked\@:
    sw      $t3,SRV_CACHED($a0)
    .else
    beqz    $t1,.Lcold\@
     nop
    lw      $t1,0($t0)
    or      $t1,$t1,$zero
.Lcold\@:
    .endif
    mfc0    $t6,$28
    mfc0    $t7,$29
    cache   0x05,0($t0)
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,SRF_D_BEFORE($a0)
    mtc0    $t6,$28
    mtc0    $t7,$29
    .endif

    .if \fetch
    /* Both arms fetch the two installed lines during preparation.
       Invalidate only the first line in the cold arm. Neither line
       aliases the copied runner. The BANK poll and primers follow. */
    li      $t0,SRI_I_LINE
    cache   0x14,0($t0)
    cache   0x14,32($t0)
    lw      $t1,SRI_COLD($a0)
    beqz    $t1,.Lfetch_tags\@
     nop
    cache   0x10,0($t0)
.Lfetch_tags\@:
    mfc0    $t6,$28
    mfc0    $t7,$29
    cache   0x04,0($t0)
    nop
    nop
    mfc0    $t3,$28
    sw      $t3,SRI_I_BEFORE($a0)
    cache   0x04,32($t0)
    nop
    nop
    mfc0    $t3,$28
    sw      $t3,SRI_I_BEFORE+4($a0)
    mtc0    $t6,$28
    mtc0    $t7,$29
    .endif

    /* Same rising BANK guard and row priming as #4061. The timed
       path is warmed here and at the redirect's second line. Only
       the designated first I line may be invalid at launch. */
    lui     $t1,0xa470
    lui     $t2,0x0001
    move    $t5,$t2
    mfc0    $t8,$9
    addiu   $t8,$t8,24000
    addiu   $t8,$t8,SRW_BANK_WAIT-24000
    mfc0    $t6,$9
2:  mfc0    $t0,$9
    lw      $t7,16($t1)
    mfc0    $t3,$9
    xor     $t4,$t5,$t7
    bne     $t4,$t2,3f
     and    $t4,$t7,$t2
    bnez    $t4,4f
     nop
3:  subu    $t4,$t3,$t8
    move    $t5,$t7
    bgez    $t4,7f
     move   $t6,$t0
    .if \fill
    /* Retain the polling dwell while leaving room for cache preparation
       ahead of the fixed opening PC. t4 is overwritten by the next poll. */
    li      $t4,10
.Ldwell\@:
    addiu   $t4,$t4,-1
    bnez    $t4,.Ldwell\@
     nop
    nop
    .else
    .rept 32
    nop
    .endr
    .endif
    b       2b
     nop
7:
    .if \victim
    li      $t0,SRV_VICTIM
    cache   0x11,0($t0)
    .endif
    .if \width
    ldc1    $f0,SRX_SAVED_FPR($a0)
    .endif
    jr      $ra
     nop
4:  sw      $t6,SRW_BANK($a0)
    sw      $t3,SRW_BANK+4($a0)
    sw      $t7,SRW_BANK+8($a0)
    .if \victim
    /* Leave room in the BANK aperture for the third primer and the
       longer replacement span. Keep the same guarded closing bound. */
    addiu   $t3,$t3,SRV_AGE
    .else
    addiu   $t3,$t3,SRW_AGE
    .endif
5:  mfc0    $t0,$9
    subu    $t0,$t0,$t3
    bltz    $t0,5b
     nop

    lw      $t0,SRW_PRIME($a0)
    lw      $t1,SRW_PRIME+4($a0)
    lw      $t2,SRW_ORIGIN($a0)
    .if \victim
    /* Prime the victim's bank as well as the original two banks.
       The local-return page control substitutes the victim's own row. */
    .if \fetch
accu_sri_prime_address:
    .elseif \settle
accu_srq_prime_address:
    .else
accu_srv_prime_address:
    .endif
    li      $t5,SRV_VICTIM_PEER
    lw      $t5,0($t5)
    or      $t5,$t5,$zero
    sw      $t5,SRV_PRIMED($a0)
    .endif
    lw      $t5,0($t0)
    or      $t5,$t5,$zero
    lw      $t6,0($t1)
    or      $t6,$t6,$zero
    sw      $t5,SRW_SEEDS($a0)
    sw      $t6,SRW_SEEDS+4($a0)

    li      $t9,\base
    addiu   $t9,$t9,.Lphase\@-\image+20
    accu_count_phase_jump $t2
.Lphase\@:
    .space 20,0
    nop
    nop
    b       .Lopening\@
     nop

    .if \fill
.Ldata_audit\@:
    /* Called only after the closing triplet and all result stores. */
    .if \width
    move    $t0,$a2
    .else
    li      $t0,SRF_LINE
    .endif
    cache   0x05,0($t0)
    nop
    nop
    mfc0    $t3,$28
    sw      $t3,SRF_D_AFTER($a0)
    .if \victim
    /* In a sham the manufactured dirty line can still be resident.
       Discard that fixture line after its post tag is sampled. */
    li      $t0,SRV_VICTIM
    cache   0x11,0($t0)
    .endif
    .if \release
    b       .Lrelease_audit\@
     nop
    .else
    dsrl32  $t8,$t8,0
    b       .Ltag_audit\@
     sw     $t8,SRF_FIRST_HIGH($a0)
    .endif
    .endif

    .org \image+\opening
.Lopening\@:
    srw_stamp $t1,$t2,$t3

    .if \compete
    /* Release the RSP at a known CPU/RCP phase. SP_STATUS readback
       orders that store before the cached runway and the DMA offer. */
    lui     $t0,0xa404
    ori     $t4,$zero,1
    sw      $t4,16($t0)
    lw      $t5,16($t0)
    mfc0    $t4,$9
    sw      $t1,SRC_LAUNCH($a0)
    sw      $t2,SRC_LAUNCH+4($a0)
    sw      $t3,SRC_LAUNCH+8($a0)
    sw      $t4,SRC_ORDERED($a0)
    sw      $t5,SRC_ORDERED+4($a0)
    .rept SRC_RUNWAY
    nop
    .endr
    srw_stamp $t1,$t2,$t3
\store:
    lw      $t8,0($a2)
\early:
    or      $v1,$t8,$zero
    or      $v1,$v1,$zero
    nop
    nop
\late:
    srw_stamp $t4,$t5,$t6
    /* The latest independent RSP BUSY tap can outlive a CPU hit.
       Keep RI, SP and the host caller off the bus through that tap. */
    li      $t7,48
.Lsrc_quiet\@:
    addiu   $t7,$t7,-1
    bnez    $t7,.Lsrc_quiet\@
     nop
    .elseif \reply
    /* Keep the first SRW1 read PC and the closing triplet. The
       patched loads and ALU shams retire into four distinct GPRs. */
    .rept MRR_FIRST_SLOT-7
    addiu   $t0,$t0,1
    .endr
\store:
    .rept MRR_TRAIN_SLOTS
    addiu   $t0,$t0,1
    .endr
\early:
    .rept SRW_ALU_CLOCKS-MRR_FIRST_SLOT-MRR_TRAIN_SLOTS-4
    addiu   $t0,$t0,1
    .endr
    or      $t8,$t8,$zero
    or      $a1,$a1,$zero
    or      $a3,$a3,$zero
    or      $v1,$v1,$zero
\late:
    srw_stamp $t4,$t5,$t6
    .elseif \settle
\store:
    or      $t8,$zero,$zero
    .rept SRQ_DEMAND-8
    addiu   $t0,$t0,1
    .endr
\early:
    .rept SRQ_CLOSE-SRQ_DEMAND
    addiu   $t0,$t0,1
    .endr
\late:
    srw_stamp $t4,$t5,$t6
    .if \fetch
accu_sri_record:
    .else
accu_srq_record:
    .endif
    .elseif \release
\store:
    or      $t8,$zero,$zero
    .rept SRD_PAD-1
    addiu   $t0,$t0,1
    .endr
\early:
    .rept SRD_DRAIN
    addiu   $t0,$t0,1
    .endr
\late:
    srw_stamp $t4,$t5,$t6
accu_srd_record:
    .else
    /* VR4300 UM §12.7.3. Patch one early load/ALU into this pad.
       The store and the MI_VERSION witness can issue independently of
       the first result. No tap or barrier separates them. */
    .rept SRW_QUIET_GAP+1
    addiu   $t0,$t0,1
    .endr
\store:
    nop
\early:
    .rept SRW_DRAIN_GAP
    addiu   $t0,$t0,1
    .endr
\late:
    addiu   $t0,$t0,1
    addiu   $t0,$t0,1
    /* Retain the first result without coupling it to either later offer. */
    or      $t8,$t8,$zero
    srw_stamp $t4,$t5,$t6
    .endif
    .if !\settle && !\release && !\compete
    .if (. - .Lopening\@ + 31) / 32 != SRW_TAG_LINES
    .error "SRW1 tag coverage"
    .endif
    .endif

    lui     $t7,0xa470
    lw      $t0,16($t7)
    sw      $t0,SRW_BANK+12($a0)
    sw      $t1,SRW_STAMP($a0)
    sw      $t2,SRW_STAMP+4($a0)
    sw      $t3,SRW_STAMP+8($a0)
    sw      $t4,SRW_STAMP+12($a0)
    sw      $t5,SRW_STAMP+16($a0)
    sw      $t6,SRW_STAMP+20($a0)
    .if \width
accu_srx_post:
    nop
    .endif
    sw      $t8,SRW_VALUE($a0)
    .if \compete
    sw      $v1,SRW_VALUE+4($a0)
    .elseif \reply
    sw      $a1,SRW_VALUE+4($a0)
    sw      $a3,MRR_TAIL($a0)
    sw      $v1,MRR_TAIL+4($a0)
    .else
    sw      $v0,SRW_VALUE+4($a0)
    .endif

    mfc0    $t6,$28
    mfc0    $t7,$29
    .if \fetch
    li      $t0,SRI_I_LINE
    cache   0x04,0($t0)
    nop
    nop
    mfc0    $t3,$28
    sw      $t3,SRI_I_AFTER($a0)
    cache   0x04,32($t0)
    nop
    nop
    mfc0    $t3,$28
    sw      $t3,SRI_I_AFTER+4($a0)
    .endif
    .if \fill
    b       .Ldata_audit\@
     nop
.Ltag_audit\@:
    .endif
    li      $t0,\base+\opening
    addiu   $t1,$a0,SRW_TAGS
    addiu   $t2,$t0,32*SRW_TAG_LINES
6:  cache   0x04,0($t0)
    addiu   $t0,$t0,32
    nop
    nop
    mfc0    $t3,$28
    addiu   $t1,$t1,4
    bne     $t0,$t2,6b
     sw     $t3,-4($t1)
    .if \settle
    addiu   $t1,$a0,SRQ_TAGS
    addiu   $t2,$t0,32*SRQ_EXTRA_TAGS
9:  cache   0x04,0($t0)
    addiu   $t0,$t0,32
    nop
    nop
    mfc0    $t3,$28
    addiu   $t1,$t1,4
    bne     $t0,$t2,9b
     sw     $t3,-4($t1)
    .endif
    mtc0    $t6,$28
    mtc0    $t7,$29
    .if \width
    ldc1    $f0,SRX_SAVED_FPR($a0)
    .endif
    .if \fetch
accu_sri_return:
    .elseif \settle
accu_srq_return:
    .elseif \victim
accu_srv_return:
    .endif
    jr      $ra
     nop

    .if \release
.Lrelease_audit\@:
    /* Observe both aliases before returning to variable-index C code.
       Then retire the fixture line so C can restore its backing. */
    lui     $t4,0x2000
    or      $t4,$t4,$t0
    lw      $t5,0($t4)
    lw      $t4,SRV_PRIMED($a0)
    sw      $t5,SRP_BACKING($a0)
    beqz    $t4,.Ltag_audit\@
     andi   $t3,$t3,0xc0
    beqz    $t3,.Ltag_audit\@
     nop
    lw      $t1,0($t0)
    lw      $t2,4($t0)
    lw      $t3,8($t0)
    lw      $t4,12($t0)
    sw      $t1,SRP_CACHED($a0)
    sw      $t2,SRV_BACKING($a0)
    sw      $t3,SRV_CACHED($a0)
    sw      $t4,SRV_PRIMED($a0)
    cache   0x15,0($t0)
    b       .Ltag_audit\@
     nop
    .endif

    .if \compete
    .if (. - .Lopening\@) < SRW_TAG_LINES * 32
    .org .Lopening\@ + SRW_TAG_LINES * 32
    .endif
    .endif
    .balign 32,0
\end:
    .endm

    srw_image accu_srw_image,accu_srw_end,accu_srw_store,accu_srw_early,accu_srw_late
    .globl accu_mrr_image, accu_mrr_end, accu_mrr_first, accu_mrr_close
    srw_image accu_mrr_image,accu_mrr_end,accu_mrr_first,.Lmrr_drain,accu_mrr_close,reply=1

    .globl accu_src_image, accu_src_end, accu_src_demand, accu_src_follow, accu_src_close
    srw_image accu_src_image,accu_src_end,accu_src_demand,accu_src_follow,accu_src_close,fill=1,compete=1
    .globl accu_src_ops
accu_src_ops:
    or      $t8,$a2,$zero       /* CPU parked at the fill slot. */
    lw      $v1,0($v0)          /* Independent ordered MI_VERSION. */
    lw      $v1,0($t8)          /* Load through the first word. */

    .balign 8
    .globl accu_src_rsp, accu_src_offer, accu_src_observe, accu_src_rsp_end
    .globl accu_src_save, accu_src_restore, accu_src_helper_end, accu_src_busy
accu_src_rsp:
    .space 4 * SRC_RSP_PREFIX,0
    ori     $t0,$zero,7
accu_src_offer:
    mtc0    $t0,$2               /* SP_RD_LEN. One eight-byte DMA. */
    or      $t0,$zero,$zero
accu_src_observe:
    .space 4 * SRC_RSP_TAIL,0
    sw      $t0,SRC_RSP_WORD($zero)
    break   0
    nop
accu_src_rsp_end:
accu_src_save:
    sw      $t0,SRC_RSP_SAVE($zero)
    break   0
    nop
accu_src_restore:
    lw      $t0,SRC_RSP_SAVE($zero)
    break   0
    nop
accu_src_helper_end:
accu_src_busy:
    mfc0    $t0,$6               /* SP_DMA_BUSY. */

    .macro mrr_ops dest
    or      \dest,$zero,$zero
    lw      \dest,0($v0)
    lw      \dest,0($a2)
    .endm
    .globl accu_mrr_ops, accu_mrr_addresses, accu_mrr_consume
accu_mrr_ops:
    mrr_ops $t8
    mrr_ops $a1
    mrr_ops $a3
    mrr_ops $v1
accu_mrr_addresses:
    andi    $a2,$a1,4
    andi    $a2,$t8,4
    addu    $a2,$v0,$a2
accu_mrr_consume:
    or      $a1,$a1,$zero
    .balign 32

    srw_image accu_srf_image,accu_srf_end,accu_srf_store,accu_srf_early,accu_srf_late,1
    srw_image accu_srv_image,accu_srv_end,accu_srv_store,accu_srv_early,accu_srv_late,1,1,SRV_CODE,SRV_OPEN_OFF
    srw_image accu_srx_image,accu_srx_end,accu_srx_store,accu_srx_early,accu_srx_late,1,0,SRV_CODE,SRV_OPEN_OFF,1
    srw_image accu_srd_image,accu_srd_end,.Lrelease_pad,accu_srd_demand,accu_srd_close,1,0,SRW_CODE,SRW_OPEN_OFF,0,1
    srw_image accu_srq_image,accu_srq_end,.Lsettle_pad,accu_srq_demand,accu_srq_close,1,1,SRV_CODE,SRV_OPEN_OFF,0,0,1
    srw_image accu_sri_image,accu_sri_end,.Lfetch_pad,accu_sri_demand,accu_sri_close,1,1,SRI_CODE,SRI_OPEN_OFF,0,0,1,1

    .balign 32,0
accu_sri_target:
    .space SRI_I_ENTRY-SRI_I_LINE,0
    /* Measure the very first instruction after the redirect. The
       other taps and return branch use only the warmed next line. */
    srw_stamp $t4,$t5,$t6
    sw      $t7,SRI_REDIRECT_TAP($a0)
accu_sri_resume:
    nop
     move   $v0,$zero
    .org accu_sri_target+SRI_I_BYTES
accu_sri_launch:
    mfc0    $t7,$9
accu_srd_allocate:
    sw      $v1,0($a2)
accu_srd_use:
    or      $t8,$t8,$zero

accu_srw_ops:
    sw      $v1,0($a1)
    or      $t8,$zero,$zero
    lw      $t8,0($a2)
    or      $v0,$zero,$zero
    lw      $v0,0($v0)
    or      $v0,$v0,$zero
accu_srf_doubleword:
    ld      $t8,0($a2)
accu_srf_store_doubleword:
    sd      $v1,0($a1)
accu_srf_sp_address:
    lui     $v0,SRF_SP_STATUS >> 16
    ori     $v0,$v0,SRF_SP_STATUS & 0xffff
accu_srf_ram_address:
    lui     $v0,SRF_PEER_WORD >> 16
    ori     $v0,$v0,SRF_PEER_WORD & 0xffff
accu_srv_peer_address:
    lui     $v0,SRV_VICTIM_PEER >> 16
    ori     $v0,$v0,SRV_VICTIM_PEER & 0xffff
accu_srv_own_prime:
    lui     $t5,SRV_VICTIM_OWN >> 16
    ori     $t5,$t5,SRV_VICTIM_OWN & 0xffff
accu_srv_intr_address:
    lui     $v0,SRV_MI_INTR >> 16
    ori     $v0,$v0,SRV_MI_INTR & 0xffff
accu_srv_mask_address:
    lui     $v0,SRV_MI_MASK >> 16
    ori     $v0,$v0,SRV_MI_MASK & 0xffff
accu_srv_ri_address:
    lui     $v0,SRV_RI_REFRESH >> 16
    ori     $v0,$v0,SRV_RI_REFRESH & 0xffff
accu_srx_first:
    or      $t8,$zero,$zero
    lw      $t8,0($a2)
    ld      $t8,0($a2)
    lbu     $t8,0($a2)
    lhu     $t8,0($a2)
    lwu     $t8,0($a2)
    lwc1    $f0,0($a2)
    ldc1    $f0,0($a2)
    lb      $t8,0($a2)
    lh      $t8,0($a2)
accu_srx_fpr_read:
    dmfc1   $t8,$f0

    /* SRH1 patches these alternatives into the same cached slot.
       $v0 and the seeded load value both name MI_VERSION in the
       read arms. The store arms preserve their address and payload. */
accu_srh_read_base:
    lw      $v0,0($t8)
accu_srh_read_waw:
    lw      $t8,0($v0)
accu_srh_use_waw:
    or      $t8,$t8,$zero
accu_srh_store_data:
    sw      $t8,0($a1)
accu_srh_store_base:
    sw      $v1,0($t8)

    .balign 32,0
accu_srp_audit:
    /* After both Count triplets and the audit of the demand tag.
       Retain the backing word before any variable-index C accesses
       can evict the cached merge. The fixed live block and demand
       line occupy different D-cache indices. */
    lui     $t0,((SRF_LINE | 0x20000000) >> 16)
    ori     $t0,$t0,SRF_LINE & 0xffff
    lw      $t1,0($t0)
    sw      $t1,SRP_BACKING($a0)
    lw      $t2,SRP_CACHED($a0)
    beqz    $t2,1f
     move   $t1,$zero
    lw      $t1,0($a2)
    cache   0x15,0($a2)         /* Hit Writeback Invalidate D. */
1:  sw      $t1,SRP_CACHED($a0)
    jr      $ra
     nop
    .balign 32,0
accu_srp_audit_end:
