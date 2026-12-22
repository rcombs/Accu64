#include "../../tests/ifetch_uncached/layout.h"
#include "ifetch_demand.inc"

    .set noreorder
    .text
    accu_ifetch_wrapper
    .globl measure_fetch
    .ent measure_fetch
measure_fetch:
    /* a0 = executable alias, a1 = deadline, a2 = report. */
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
    move    $s0,$a0
    move    $s1,$a1
    move    $s2,$a2
    lui     $s3,0xa440
    /* The cached alias is used only for the warm tight body. Fill it
       here, after the C setup and before the first measured instruction. */
    srl     $t0,$s0,29
    li      $t1,4
    bne     $t0,$t1,2f
     nop
    cache   0x14,0($s0)
    cache   0x14,IFETCH_LINE_BYTES($s0)
2:
    la      $t0,.Lhot
    la      $t1,.Lhot_end
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    b       .Lhot
     nop

    .balign 32
.Lhot:
    mfc0    $t0,$9
    subu    $t0,$t0,$s1
    bltz    $t0,.Lhot
     nop

    mfc0    $s4,$9
    lw      $s5,16($s3)
    mfc0    $s6,$9
    /* Consecutive cached Count reads expose the half-Count phase.
       The loop initializer occupies the existing delay slot. */
    mfc0    $t4,$9
    mfc0    $s7,$9
    jalr    $s0
     li     $a1,4
    mfc0    $t0,$9
    mfc0    $t1,$9
    lw      $t2,16($s3)
    mfc0    $t3,$9

    sw      $s4,OPEN_LO($s2)
    sw      $s5,OPEN_LINE($s2)
    sw      $s6,OPEN_HI($s2)
    sw      $t1,CLOSE_LO($s2)
    sw      $t2,CLOSE_LINE($s2)
    sw      $t3,CLOSE_HI($s2)
    sw      $s7,OUTER_START($s2)
    sw      $t0,OUTER_STOP($s2)
    sw      $v0,INNER_START($s2)
    sw      $v1,INNER_STOP($s2)
    sw      $a2,RETURN_TAG($s2)
    sw      $a1,RETURN_COUNTER($s2)
    sw      $t4,PHASE_COUNT($s2)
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
    .balign 32
.Lhot_end:
    .end measure_fetch
    accu_ifetch_wrapper_end

    /* Position independent, copied to the same RDRAM instruction page.
       The caller supplies four iterations and receives both raw Counts. */
    .section .rodata.uncached_fetch,"a",@progbits
    .macro body name
    .balign 4
    .globl \name,\name\()_end
\name:
    mfc0    $v0,$9
     nop
    .endm

    .macro end_body name,tag
    mfc0    $v1,$9
     nop
    subu    $a3,$v1,$v0
    jr      $ra
     ori    $a2,$zero,\tag
\name\()_end:
    .endm

    body fetch_tight
2:  nop
    addiu   $a1,$a1,-1
    bnez    $a1,2b
     nop
    end_body fetch_tight,TIGHT_TAG
    .if fetch_tight_end - fetch_tight > 2 * IFETCH_LINE_BYTES
    .error "Warm target extends beyond its reserved I-cache indices"
    .endif

    body fetch_untaken
    .rept   4
    nop
    addiu   $a1,$a1,-1
    bne     $a1,$a1,3f
     nop
3:
    .endr
    end_body fetch_untaken,UNTAKEN_TAG

    body fetch_count
    end_body fetch_count,COUNT_TAG

    body fetch_cross
    .rept 63
    nop
    .endr
    end_body fetch_cross,CROSS_TAG

    .section .text.accu64.after_scopes.final.3.ifetch_vertical,"ax",@progbits
    .balign IFETCH_CODE_ALIGN
.Lvertical_block:
    .space IFETCH_TARGET_BYTES
    .globl measure_vertical_fetch
    .ent measure_vertical_fetch
measure_vertical_fetch:
    /* a0 = uncached entry, a1 = deadline, a2 = clock record. */
    move    $t9,$ra
    move    $t5,$a2
    la      $t0,.Lvertical_hot
    la      $t1,.Lvertical_hot_end
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    b       .Lvertical_hot
     nop

    .balign 32
.Lvertical_hot:
    mfc0    $t0,$9
    subu    $t0,$t0,$a1
    bltz    $t0,.Lvertical_hot
     nop
    mfc0    $t2,$9
    mfc0    $t3,$9
    jalr    $a0
     li     $a1,4
    mfc0    $t0,$9
    mfc0    $t1,$9
    sw      $t2,VERTICAL_START_PRE($t5)
    sw      $t3,VERTICAL_START($t5)
    sw      $t0,VERTICAL_STOP($t5)
    sw      $t1,VERTICAL_STOP_POST($t5)
    sw      $v0,VERTICAL_INNER_START($t5)
    sw      $v1,VERTICAL_INNER_STOP($t5)
    sw      $a2,VERTICAL_RETURN_TAG($t5)
    sw      $a1,VERTICAL_RETURN_COUNTER($t5)
    jr      $t9
     nop
    .balign 32
.Lvertical_hot_end:
    .end measure_vertical_fetch
    .org .Lvertical_block + IFETCH_CODE_ALIGN
