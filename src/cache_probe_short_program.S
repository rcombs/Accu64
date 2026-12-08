#include "cache_probe_short.h"

    .set noreorder
    .set noat
    .text

    .macro sample_tag address, offset
    cache   0x05,0(\address)
    nop
    nop
    nop
    mfc0    $t5,$28
    nop
    sw      $t5,\offset($a0)
    .endm

    .macro short_work name, extra, retouch
    .balign 32
    .globl \name, \name\()_end
    .ent \name
\name:
    /* The plan and capture are uncached. No stack accesses between
       setting the cache tags and checking the replacement. */
    lw      $t0,SHORT_OLD($a0)
    lw      $t1,SHORT_INCOMING($a0)
    lw      $t2,SHORT_DEMAND($a0)
    lw      $t3,SHORT_TRIGGER($a0)
    lw      $t4,SHORT_DEADLINE($a0)
    lw      $t5,SHORT_DIRTY($a0)
    lw      $t6,SHORT_HOT($a0)
    mfc0    $a2,$28
    mfc0    $a3,$29
    cache   0x01,0($t0)
    cache   0x01,0($t2)
    sync
    li      $t7,SHORT_MARKER
    sw      $t7,8($t0)
    bnez    $t5,1f
     nop
    cache   0x19,0($t0)
1:
    sync
    beqz    $t6,2f
     lui    $t7,0x2000
    lw      $t8,0($t2)
2:
    or      $t9,$t0,$t7
    lw      $t7,8($t9)
    sw      $t7,SHORT_BACKING_BEFORE($a0)
    sample_tag $t0,SHORT_PRIMARY_TAG_BEFORE
    sample_tag $t2,SHORT_DEMAND_TAG_BEFORE
    sync
    mfc0    $t5,$9
    sw      $t5,SHORT_PRIME_END($a0)

    .if \retouch
    /* Complete diagnostic writes before the selected uncached read.
       Retain its value and times in registers through both timed loads.
       The extra block is 64 bytes to preserve their cache-line offsets. */
    lw      $v0,SHORT_RETOUCH_ADDRESS($a0)
    lw      $v1,SHORT_RETOUCH_TARGET($a0)
    sync
5:
    mfc0    $t5,$9
    subu    $t6,$t5,$v1
    bltz    $t6,5b
     nop
    mfc0    $t5,$9
    lw      $t0,0($v0)
    or      $t0,$t0,$zero
    mfc0    $t6,$9
    mthi    $t5
    mtlo    $t6
    nop
    nop
    nop
    .endif

3:
    mfc0    $t5,$9
    subu    $t6,$t5,$t3
    bltz    $t6,3b
     nop
    mfc0    $t3,$9
    lw      $v0,0($t1)
    or      $v0,$v0,$zero
    mfc0    $t7,$9
    .if \extra
    /* With the shorter absolute deadlines, the Count polling loop can
       skip certain primary-to-demand separations. Jump into warmed NOPs
       using the last return stamp. Each step adds two CPU issue slots. */
    subu    $t5,$t4,$t7
    addiu   $t5,$t5,-2
    /* Retouch's shorter schedules need at most 24 Count of this sled.
       Place the final Count/LW and its following fetches at the original
       offsets despite the 64-byte retouch prologue. */
    sltiu   $t6,$t5,32 - 8 * \retouch
    subu    $t6,$zero,$t6
    and     $t5,$t5,$t6
    sll     $t5,$t5,3
    subu    $t5,$a1,$t5
    jr      $t5
     nop
    .rept 64 - 16 * \retouch
    nop
    .endr
    .globl \name\()_delay_end
\name\()_delay_end:
    .else
4:
    mfc0    $t5,$9
    subu    $t6,$t5,$t4
    bltz    $t6,4b
     nop
    .endif
    mfc0    $t4,$9
    lw      $v1,0($t2)
    or      $v1,$v1,$zero
    mfc0    $t8,$9

    sw      $t3,SHORT_PRIMARY_START($a0)
    sw      $t7,SHORT_PRIMARY_RETURN($a0)
    sw      $t4,SHORT_DEMAND_START($a0)
    sw      $t8,SHORT_DEMAND_RETURN($a0)
    sw      $v0,SHORT_PRIMARY_VALUE($a0)
    sw      $v1,SHORT_DEMAND_VALUE($a0)
    .if \retouch
    mfhi    $t5
    mflo    $t6
    sw      $t5,SHORT_RETOUCH_LO($a0)
    sw      $t6,SHORT_RETOUCH_HI($a0)
    sw      $t0,SHORT_RETOUCH_VALUE($a0)
    .endif
    sample_tag $t1,SHORT_PRIMARY_TAG_AFTER
    sample_tag $t2,SHORT_DEMAND_TAG_AFTER
    lw      $t5,8($t9)
    sw      $t5,SHORT_BACKING_AFTER($a0)
    mtc0    $a2,$28
    mtc0    $a3,$29
    nop
    jr      $ra
     nop
\name\()_end:
    .end \name
    .endm

    short_work accu_cache_short_work,0,0
    short_work accu_cache_short_delay,1,0
    short_work accu_cache_retouch_work,0,1
    short_work accu_cache_retouch_delay,1,1
