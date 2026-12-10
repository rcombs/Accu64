#include "cache_probe_short.h"
#include "cache_probe_sustain.h"
#include "cache_probe_short_stamps.inc"

    .set noreorder
    .set noat

    .macro sustain_pause
    addiu   $v0,$v1,-1
991: bnez  $v0,991b
     addiu  $v0,$v0,-1
    .endm

    .macro sustain_work name, spaced
    .balign 32
    .globl \name, \name\()_end
    .ent \name
\name:
    .if \spaced
    addiu   $sp,$sp,-80
    sd      $fp,64($sp)
    sd      $gp,72($sp)
    .else
    addiu   $sp,$sp,-64
    .endif
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)

    lw      $t0,SHORT_OLD($a0)
    lw      $t1,SHORT_INCOMING($a0)
    lw      $t2,SHORT_DEMAND($a0)
    lw      $t3,SHORT_TRIGGER($a0)
    lw      $t4,SHORT_DEADLINE($a0)
    lw      $s5,SUSTAIN_PREFIX_TARGET($a0)
    lw      $s7,SUSTAIN_HISTORY($a0)
    .if \spaced
    lw      $v1,SUSTAIN_PAUSE_ITERATIONS($a0)
    .endif
    mfc0    $a2,$28
    mfc0    $a3,$29

    /* Each prefix pair conflicts at its own index. For the hot sham
       seed that index with the incoming line before running the LW. */
    li      $t7,SHORT_MARKER
    bnez    $s7,1f
     move   $t8,$t0
    move    $t8,$t1
1:  addiu   $t8,$t8,-16*SUSTAIN_LINES
    addiu   $t6,$t8,16*SUSTAIN_LINES
2:  cache   0x01,0($t8)
    sync
    lw      $t5,0($t8)
    beqz    $s7,3f
     addiu  $v0,$s7,-SUSTAIN_CLEAN
    sw      $t7,8($t8)
    bnez    $v0,3f
     nop
    cache   0x19,0($t8)
3:  addiu   $t8,$t8,16
    bne     $t8,$t6,2b
     nop

    cache   0x01,0($t0)
    cache   0x01,0($t2)
    sync
    lw      $t6,SHORT_DIRTY($a0)
    sw      $t7,8($t0)
    bnez    $t6,4f
     lui    $t9,0x2000
    cache   0x19,0($t0)
4:  sync
    or      $t9,$t9,$t0
    lw      $t7,8($t9)
    sw      $t7,SHORT_BACKING_BEFORE($a0)
    sample_tag $t0,SHORT_PRIMARY_TAG_BEFORE
    sample_tag $t2,SHORT_DEMAND_TAG_BEFORE
    sync
    mfc0    $t5,$9
    sw      $t5,SHORT_PRIME_END($a0)

    /* Read exactly the same incoming addresses for every history. */
5:  mfc0    $t5,$9
    subu    $t6,$t5,$s5
    bltz    $t6,5b
     nop
    short_read $s0,$s4,$s1,-16*SUSTAIN_LINES,$t1
    .set idx,-16*(SUSTAIN_LINES-1)
    .if \spaced
    .rept SUSTAIN_LINES-3
    sustain_pause
    lw      $t8,idx($t1)
    addu    $s4,$s4,$t8
    .set idx,idx+16
    .endr
    sustain_pause
    short_read $fp,$t8,$gp,-32,$t1
    addu    $s4,$s4,$t8
    sustain_pause
    .else
    .rept SUSTAIN_LINES-2
    lw      $t8,idx($t1)
    addu    $s4,$s4,$t8
    .set idx,idx+16
    .endr
    .endif
    short_read $s2,$t8,$s3,-16,$t1
    addu    $s4,$s4,$t8

6:  mfc0    $t5,$9
    subu    $t6,$t5,$t3
    bltz    $t6,6b
     nop
    short_read $t3,$v0,$t7,0,$t1
7:  mfc0    $t5,$9
    subu    $t6,$t5,$t4
    bltz    $t6,7b
     nop
    short_read $t4,$v1,$t8,0,$t2
    /* The first ordered backing read can itself wait on the victim.
       Take it before tag reads or any diagnostic output stores. */
    short_read $t6,$a1,$s6,8,$t9

    sw      $t3,SHORT_PRIMARY_START($a0)
    sw      $t7,SHORT_PRIMARY_RETURN($a0)
    sw      $t4,SHORT_DEMAND_START($a0)
    sw      $t8,SHORT_DEMAND_RETURN($a0)
    sw      $v0,SHORT_PRIMARY_VALUE($a0)
    sw      $v1,SHORT_DEMAND_VALUE($a0)
    sw      $a1,SHORT_BACKING_AFTER($a0)
    sw      $s0,SUSTAIN_FIRST_START($a0)
    sw      $s1,SUSTAIN_FIRST_RETURN($a0)
    sw      $s2,SUSTAIN_LAST_START($a0)
    sw      $s3,SUSTAIN_LAST_RETURN($a0)
    sw      $s4,SUSTAIN_SUM($a0)
    sw      $t6,SUSTAIN_ORDER_START($a0)
    sw      $s6,SUSTAIN_ORDER_RETURN($a0)
    .if \spaced
    sw      $fp,SUSTAIN_PENULT_START($a0)
    sw      $gp,SUSTAIN_PENULT_RETURN($a0)
    .endif
    sample_tag $t1,SHORT_PRIMARY_TAG_AFTER
    sample_tag $t2,SHORT_DEMAND_TAG_AFTER
    mtc0    $a2,$28
    mtc0    $a3,$29

    ld      $s7,56($sp)
    ld      $s6,48($sp)
    ld      $s5,40($sp)
    ld      $s4,32($sp)
    ld      $s3,24($sp)
    ld      $s2,16($sp)
    ld      $s1,8($sp)
    ld      $s0,0($sp)
    .if \spaced
    ld      $fp,64($sp)
    ld      $gp,72($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .else
    jr      $ra
     addiu  $sp,$sp,64
    .endif
\name\()_end:
    .end \name
    .endm

    .text
    sustain_work accu_cache_sustain_work, 0

    .section .text.accu64.after_timing.cache_refill_spacing_program,"ax",@progbits
    sustain_work accu_cache_sustain_spacing_work, 1
