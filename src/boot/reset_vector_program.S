#include "reset_timing_layout.h"
#include "reset_vector_layout.h"

    .set noreorder
    .set noat
    .section .rodata.reset_vector,"a",@progbits
    .balign 32
    .globl rvw_vector, rvw_vector_end, rvw_handler, rvw_handler_exit, rvw_handler_end
    .globl rvw_wait, rvw_wait_end, rvw_sample, rvw_clean_begin, rvw_clean_end
    .globl rvw_update, rvw_store, rvw_wait_return, rvw_local_access

/* Keep the first tap identical in the two arms. A fill can cross the
   later taps, so only an undisturbed three-slot triplet resolves a half. */
rvw_vector:
    mfc0    $k1,$9
    lui     $k0,RVW_TRACE>>16
    sw      $k1,(RVW_TRACE&0xffff)+RVW_VECTOR_TAPS($k0)
    mfc0    $k1,$9
    nop
    sw      $k1,(RVW_TRACE&0xffff)+RVW_VECTOR_TAPS+4($k0)
    mfc0    $k1,$9
    j       RVW_HANDLER
     sw     $k1,(RVW_TRACE&0xffff)+RVW_VECTOR_TAPS+8($k0)
rvw_vector_end:

    .macro tag reg, base, displacement
    cache   0x04,\displacement(\base)
    nop
    nop
    mfc0    \reg,$28
    nop
    nop
    .endm

    .balign 32
rvw_handler:
    /* Only k0/k1 are written. WatchLo is cleared before any data
       observation. §6.4.17 describes the precise ordinary Watch. */
    mtc0    $zero,$18
    lui     $k0,RIT_EARLY_RECORD>>16
    lw      $k1,(RVW_TRACE&0xffff)+RVW_VECTOR_TAPS($k0)
    nop
    sw      $k1,(RIT_EARLY_RECORD&0xffff)($k0)
    mfc0    $k1,$13
    nop
    nop
    sw      $k1,(RIT_EARLY_RECORD&0xffff)+4($k0)
    mfc0    $k1,$14
    nop
    nop
    sw      $k1,(RIT_EARLY_RECORD&0xffff)+8($k0)
    mfc0    $k1,$12
    nop
    nop
    sw      $k1,(RIT_EARLY_RECORD&0xffff)+12($k0)
    mfc0    $k1,$16
    nop
    nop
    sw      $k1,(RIT_EARLY_RECORD&0xffff)+RIT_EARLY_CONFIG($k0)
    mfc0    $k1,$18
    nop
    nop
    sw      $k1,(RIT_EARLY_RECORD&0xffff)+RIT_EARLY_DISARMED($k0)
    lw      $k1,(RIT_RETAIN&0xffff)+RIT_NONCE($k0)
    nop
    nor     $k1,$k1,$zero
    sw      $k1,(RIT_EARLY_RECORD&0xffff)+RIT_EARLY_RECEIPT($k0)

    mfc0    $k1,$30
    sw      $t2,(RVW_TRACE&0xffff)+RVW_ISSUE_TAPS($k0)
    sw      $s2,(RVW_TRACE&0xffff)+RVW_ISSUE_TAPS+4($k0)
    sw      $k1,(RVW_TRACE&0xffff)+RVW_ERROR_EPC($k0)
    sw      $s3,(RVW_TRACE&0xffff)+RVW_ISSUE_TAPS+8($k0)
    sw      $t6,(RVW_TRACE&0xffff)+RVW_COMMITTED($k0)
    mfc0    $k1,$28
    nop
    nop
    sw      $k1,(RVW_TRACE&0xffff)+RVW_TAG_SAVE($k0)
    mfc0    $k1,$29
    nop
    nop
    sw      $k1,(RVW_TRACE&0xffff)+RVW_TAG_SAVE+4($k0)
    lui     $k0,RIT_VECTOR>>16
    tag     $k1,$k0,(RIT_VECTOR&0xffff)
    lui     $k0,RVW_TRACE>>16
    sw      $k1,(RVW_TRACE&0xffff)+RVW_AFTER($k0)
    lui     $k0,RVW_GUARD_LINE>>16
    tag     $k1,$k0,(RVW_GUARD_LINE&0xffff)
    lui     $k0,RVW_TRACE>>16
    sw      $k1,(RVW_TRACE&0xffff)+RVW_AFTER+4($k0)
    lw      $k1,(RVW_TRACE&0xffff)+RVW_TAG_SAVE($k0)
    nop
    mtc0    $k1,$28
    lw      $k1,(RVW_TRACE&0xffff)+RVW_TAG_SAVE+4($k0)
    nop
    mtc0    $k1,$29
    sync
    nop
rvw_handler_exit:
    eret
     nop
rvw_handler_end:

    .balign 32
rvw_wait:
    /* a0 selects the vector line state, a1 is the Count budget and
       a2 requests a local surrogate with the same vector and handler. */
    lui     $t0,RIT_RESET_SAVE>>16
    sd      $s2,(RIT_RESET_SAVE&0xffff)($t0)
    sd      $s3,(RIT_RESET_SAVE&0xffff)+8($t0)
    mfc0    $t8,$28
    mfc0    $t9,$29
    li      $t0,RVW_WAIT
    addiu   $t1,$t0,RVW_WAIT_BYTES
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop

    /* No calls or overlapping I-cache indices from here to the Watch.
       The independent guard line is filled in both arms. VR4300 §11.4. */
    lui     $t0,RVW_GUARD_LINE>>16
    cache   0x14,(RVW_GUARD_LINE&0xffff)($t0)
    tag     $t7,$t0,(RVW_GUARD_LINE&0xffff)
    lui     $t0,RIT_VECTOR>>16
    cache   0x14,(RIT_VECTOR&0xffff)($t0)
    bnez    $a0,.Lread_tag
     nop
    cache   0x00,(RIT_VECTOR&0xffff)($t0)
.Lread_tag:
    tag     $t4,$t0,(RIT_VECTOR&0xffff)
    lui     $t0,RVW_TRACE>>16
    sw      $t4,(RVW_TRACE&0xffff)+RVW_BEFORE($t0)
    sw      $t7,(RVW_TRACE&0xffff)+RVW_BEFORE+4($t0)
    mtc0    $t8,$28
    mtc0    $t9,$29
    sync
    bnez    $a2,.Llocal
     nop

    li      $t0,RIT_RETAIN
    mfc0    $t1,$9
    nop
    nop
    sw      $t1,RIT_BEGIN($t0)
    move    $a2,$t1
.Lpoll:
    mfc0    $t2,$9
    mfc0    $t3,$13
    subu    $t4,$t2,$t1
    andi    $v1,$t3,RIT_IP4
    bnez    $v1,.Lprenmi
     sltu   $t4,$t4,$a1
    beqz    $t4,rvw_wait_return
     move   $a2,$t2
    b       .Lpoll
     nop
.Lprenmi:
    mfc0    $t4,$9
    sw      $a2,RIT_NEGATIVE($t0)
    sw      $t3,RIT_CAUSE($t0)
    sw      $t4,RIT_POSITIVE($t0)
    ori     $t5,$zero,RIT_PRENMI
    sw      $t5,RIT_STATE($t0)
    addiu   $t5,$t0,RIT_SAMPLE_A
    addiu   $t6,$t4,-RIT_PERIOD
    sync

    /* Three half-rate Count samples followed by a branch-free run.
       With a matching checkpoint, an aligned ErrorEPC in the marked
       run identifies the next slot (§§6.3.3, 6.3.12 and 6.4.6). */
    .balign 32
rvw_sample:
    mfc0    $t2,$9
    nop
    nop
    mfc0    $s2,$9
    nop
    nop
    mfc0    $s3,$9
    nop
    nop
rvw_clean_begin:
    .rept 112
    nop
    .endr
rvw_clean_end:
    subu    $t4,$t2,$t1
    sltu    $t4,$t4,$a1
    beqz    $t4,rvw_wait_return
     subu   $t4,$t2,$t6
    sltiu   $t4,$t4,RIT_PERIOD
    bnez    $t4,rvw_sample
     nor    $t8,$t2,$zero
rvw_update:
    dsll32  $t7,$t2,0
    dsll32  $t8,$t8,0
    dsrl32  $t8,$t8,0
    or      $t7,$t7,$t8
rvw_store:
    sd      $t7,0($t5)
    xori    $t5,$t5,8
    b       rvw_sample
     move   $t6,$t2

rvw_wait_return:
    move    $v0,$zero
.Lreturn:
    lui     $t0,RIT_RESET_SAVE>>16
    ld      $s2,(RIT_RESET_SAVE&0xffff)($t0)
    ld      $s3,(RIT_RESET_SAVE&0xffff)+8($t0)
    jr      $ra
     nop

.Llocal:
    lui     $t0,0xa404
    move    $t6,$zero
    mfc0    $t2,$9
    nop
    nop
    mfc0    $s2,$9
    nop
    nop
    mfc0    $s3,$9
    nop
    nop
rvw_local_access:
    lw      $v0,0x10($t0)
    lui     $t0,RVW_TRACE>>16
    sw      $v0,(RVW_TRACE&0xffff)+RVW_RETURNED($t0)
    b       .Lreturn
     nop
rvw_wait_end:
