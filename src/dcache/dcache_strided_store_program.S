#include "../../tests/dcache_strided_store/layout.h"

    .set noreorder
    .text
    .balign 32
    .globl accu_dcache_strided_store
    .ent accu_dcache_strided_store
accu_dcache_strided_store:
    /* Cached target and victim, uncached clock record and ordered word. */
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    move    $s1,$a2
    lui     $s2,0xa440
    lw      $s3,DELAY($s1)
    move    $s0,$a3

    /* The runner and warmed region are inside one I-cache span. Only
     * uncached reads and MMIO follow the cache prime before timed work. */
    la      $t0,.Llaunch
    la      $t1,.Lwarm_end
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop

    lw      $t0,STATE($s1)
    lw      $t1,LINES($s1)
    bnez    $t0,.Lselected
     move   $t2,$a1
    move    $t2,$a0
.Lselected:
    sll     $t1,$t1,4
    addu    $t3,$t2,$t1
    li      $t4,2
    beq     $t0,$t4,.Ldirty
     lui    $t4,VICTIM_TAG >> 16
.Lclean:
    lw      $t5,12($t2)
    addiu   $t2,$t2,LINE_BYTES
    bne     $t2,$t3,.Lclean
     nop
    b       .Lprepared
     nop
.Ldirty:
    ori     $t4,$t4,VICTIM_TAG & 0xffff
    sw      $t4,12($t2)
    addiu   $t2,$t2,LINE_BYTES
    bne     $t2,$t3,.Ldirty
     nop
.Lprepared:
    sync
    lui     $t0,0x2000
    or      $s6,$a1,$t0
    addu    $t1,$s6,$t1
    lw      $t2,12($s6)
    lw      $t3,-4($t1)
    sw      $t2,ALIAS_FIRST_BEFORE($s1)
    sw      $t3,ALIAS_LAST_BEFORE($s1)
    move    $a1,$t1
    lw      $t0,TARGET_OFFSET($s1)
    addu    $a0,$a0,$t0

    lw      $t0,KERNEL($s1)
    la      $s7,.Lsparse
    beqz    $t0,.Ltail_select
     nop
    la      $s7,.Lpacked_zero
    addiu   $t0,$t0,-1
    beqz    $t0,.Ltail_select
     nop
    la      $s7,.Lpacked_eight
.Ltail_select:
    lw      $t0,TAIL($s1)
    la      $a3,.Lsync_tail
    beqz    $t0,.Llaunch
     nop
    la      $a3,.Lordered_tail
#include "dcache_zero_phase_launch.inc"

.Lawait:
    mfc0    $t4,$9
    subu    $t4,$t4,$t5
    bltz    $t4,.Lawait
     nop
    jr      $s7
     li     $t9,RECORDS/2-1

    /* All bodies issue six stores and two identical pointer advances
     * per pair of records. Packed arms put neighboring words together.
     * The shifted packed arm leaves the first and last lines half used. */
    .macro record_pair a,b,c,d,e,f
    sw      $zero,\a($a0)
    sw      $zero,\b($a0)
    sw      $zero,\c($a0)
    addiu   $a0,$a0,RECORD_BYTES
    sw      $zero,\d($a0)
    sw      $zero,\e($a0)
    sw      $zero,\f($a0)
    addiu   $a0,$a0,RECORD_BYTES
    .endm

    .macro body label,a,b,c,d,e,f,first
    .balign 32
\label:
    mfc0    $t0,$9
    record_pair \first,\b,\c,\d,\e,\f
1:
    record_pair \a,\b,\c,\d,\e,\f
    addiu   $t9,$t9,-1
    bnez    $t9,1b
     nop
    mfc0    $t2,$9
    jr      $a3
     nop
    .endm

    body .Lsparse,       0,8,16,0,8,16,0
    body .Lpacked_zero,  0,4,16,-4,8,12,0
    body .Lpacked_eight,-4,8,12,0,4,16,0

    .balign 32
.Lsync_tail:
    mfc0    $t3,$9
    sync
    mfc0    $t7,$9
    b       .Lrecord
     move   $t8,$zero
    .balign 32
.Lordered_tail:
    mfc0    $t3,$9
    lw      $t8,0($s0)
    xori    $t8,$t8,ORDER_XOR
    mfc0    $t7,$9
.Lrecord:
    sync
    mfc0    $t4,$9
    lw      $v1,16($s2)
    mfc0    $t5,$9
    sw      $t0,ISSUE_START($s1)
    sw      $t2,ISSUE_END($s1)
    sw      $t3,TAIL_START($s1)
    sw      $t7,TAIL_END($s1)
    sw      $t8,ORDER_VALUE($s1)
    sw      $t4,END_BEAM_LO($s1)
    sw      $v1,END_BEAM($s1)
    sw      $t5,END_BEAM_HI($s1)
    lw      $t0,12($s6)
    lw      $t1,-4($a1)
    sw      $t0,ALIAS_FIRST_AFTER($s1)
    sw      $t1,ALIAS_LAST_AFTER($s1)
    move    $v0,$zero
.Lreturn:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .balign 32
.Lwarm_end:
    .end accu_dcache_strided_store
    /* The preloader and live code cannot share an index. */
    .org accu_dcache_strided_store + 0x400, 0
