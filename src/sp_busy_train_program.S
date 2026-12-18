#include "sp_busy_train_layout.h"
#include "sp_parcel_refill_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .macro sampler code,end,release,load,row=0
    .balign 32
    .globl \code,\end,\release,\load
\code:
    addiu   $t0,$a1,SBT_CODE_BYTES
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t0,1b
     nop
    sync
    li      $t6,SBT_DEMAND
    lw      $t0,0($t6)
    .if \row
    b       .Lwarm_clock\@
     nop
.Lclock_warm\@:
    .else
    lui     $t7,0xa470
    mfc0    $t9,$9
    .endif
    li      $t5,SBT_EDGE_LIMIT
2:  mfc0    $t0,$9
    lw      $t2,16($t7)
    mfc0    $a1,$9
    subu    $t4,$a1,$t9
    sltu    $t4,$t4,$t5
    beqz    $t4,.Ledge_timeout\@
     sll    $t4,$t2,15
    bltz    $t4,2b
     nop
3:  move    $t8,$t0
    move    $t3,$t2
    mfc0    $t0,$9
    lw      $t2,16($t7)
    mfc0    $a1,$9
    subu    $t4,$a1,$t9
    sltu    $t4,$t4,$t5
    beqz    $t4,.Ledge_timeout\@
     sll    $t4,$t2,15
    bgez    $t4,3b
     nop
    addiu   $t1,$a1,SBT_RELEASE_AGE
    sw      $t8,SBT_BANK($a0)
    sw      $a1,SBT_BANK+4($a0)
    sw      $t3,SBT_BANK+8($a0)
    sw      $t2,SBT_BANK+12($a0)
    .if \row
    b       .Lprime_gate\@
     nop
.Lprime_return\@:
    lui     $t7,0xa404
    nop
    nop
    .else
    li      $t0,SBT_SOURCE
    lw      $a3,0($t0)           /* Last bus access before release primes the source. */
    lui     $t7,0xa404
    ori     $t0,$zero,1
    .endif
4:  mfc0    $v0,$9
    subu    $t2,$v0,$t1
    bltz    $t2,4b
    .if \row
     ori    $t0,$zero,1
    .else
     nop
    .endif
\release:
    sw      $t0,16($t7)
    sync
    mfc0    $v1,$9

    .rept 64
    nop
    .endr
    mfc0    $t8,$9
\load:
    lw      $a2,0($t6)
    addu    $a2,$a2,$zero
    mfc0    $t9,$9
    move    $t3,$zero
    move    $t4,$zero
5:  mfc0    $t0,$9
    mfc0    $t2,$13
    mfc0    $t1,$9
    andi    $t5,$t2,0x400
    bnez    $t5,6f
     subu   $t5,$t1,$v0
    move    $t3,$t0
    move    $t4,$t1
    sltiu   $t5,$t5,SBT_DONE_AGE
    bnez    $t5,5b
     nop
6:  mfc0    $t5,$9
    subu    $t5,$t5,$v0
    sltiu   $t5,$t5,SBT_DONE_AGE
    bnez    $t5,6b
     nop
    sw      $v0,SBT_RELEASE($a0)
    sw      $v1,SBT_RELEASE+4($a0)
    sw      $t8,SBT_LOAD($a0)
    sw      $t9,SBT_LOAD+4($a0)
    sw      $a2,SBT_LOAD+8($a0)
    sw      $t3,SBT_IRQ($a0)
    sw      $t4,SBT_IRQ+4($a0)
    sw      $t0,SBT_IRQ+8($a0)
    sw      $t1,SBT_IRQ+12($a0)
    sw      $t2,SBT_IRQ+16($a0)
    sw      $a3,SBT_PRIME($a0)
    .if \row
    sw      $at,SBT_PRIME_SPAN($a0)
    sw      $a1,SBT_PRIME_SPAN+4($a0)
    .endif
    andi    $v0,$t2,0x400
    jr      $ra
     sltiu  $v0,$v0,1
.Ledge_timeout\@:
    jr      $ra
     ori    $v0,$zero,2
    .if \row
.Lwarm_clock\@:
    /* The case record can share this D-cache index. Warm the bank
       witness line inside the image before aligning to the edge. */
    lw      $t0,SBT_BANK($a0)
    lui     $t7,0xa470
    b       .Lclock_warm\@
     mfc0   $t9,$9
.Lprime_gate\@:
    /* Gate the same uncached issue slot even if a preceding RI sample or
       scratch access took a different amount of time. The full image was
       prefetched on entry. Release still uses the original edge age. */
    addiu   $t0,$a1,SBT_PRIME_AGE
7:  mfc0    $at,$9
    subu    $t2,$at,$t0
    bltz    $t2,7b
     nop
    mfc0    $at,$9
    .globl sbt_row_prime
sbt_row_prime:
    lw      $a3,0($a2)
    addu    $a3,$a3,$zero
    mfc0    $a1,$9
    b       .Lprime_return\@
     nop
    .endif
    .space SBT_CODE_BYTES-(.-\code)
\end:
    .endm

    sampler sbt_cpu,sbt_cpu_end,sbt_release,sbt_load
    sampler sbt_row_cpu,sbt_row_cpu_end,sbt_row_release,sbt_row_load,1

    .if (sbt_release-sbt_cpu) != (sbt_row_release-sbt_row_cpu)
    .error "SBT1 prime changes the HALT release PC"
    .endif
    .if (sbt_load-sbt_cpu) != (sbt_row_load-sbt_row_cpu)
    .error "SBT1 prime changes the resident load PC"
    .endif

    .globl sbt_store_prime
sbt_store_prime:
    sw      $a3,0($a2)
    sync

/* Anchor is the RLD1/PCR1 offer path, polling loop and finish marker. */
#undef PCR_RSP_TAIL
#define PCR_RSP_TAIL 12
#define PARCEL_RSP_START sbt_rsp
#define PARCEL_RSP_END sbt_anchor_end
#define PARCEL_RSP_LENGTH sbt_length
#define PARCEL_RSP_OFFER sbt_offer
#define PARCEL_RSP_BREAK sbt_break
#define PARCEL_RSP_PRE_MARKER sbt_pre
#define PARCEL_RSP_RESTORE sbt_restore_rsp
#include "sp_parcel_worker.inc"

    .globl sbt_tap,sbt_marker,sbt_return,sbt_rsp_end
    .rept SBT_HEADROOM
    nop
    .endr
sbt_tap:
    nop                         /* CPU patches only these selected RSP slots. */
sbt_marker:
    mtc0    $4,$4                /* Sticky MI.SP, with CPU interrupts masked. */
    .rept 132
    nop
    .endr
    sw      $1,SBT_RSP_RESULT($zero)
    sw      $2,SBT_RSP_RESULT+4($zero)
    sw      $3,SBT_RSP_RESULT+8($zero)
sbt_return:
    nop                         /* Jump to the anchor's register restore and BREAK. */
    nop
sbt_rsp_end:
    .set pop
