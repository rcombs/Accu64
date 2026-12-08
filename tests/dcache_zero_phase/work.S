#include "layout.h"

    .set noreorder
    .text
    .balign 32
    .globl zero_phase_work
    .ent zero_phase_work
zero_phase_work:
    /* Target, alias, uncached sample, initial state: warm/clean/dirty. */
    addiu   $sp,$sp,-48
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)

    move    $s0,$a0
    move    $s1,$a2
    lui     $s2,0xa440
    lw      $s3,DELAY($s1)

    /* Warm the full launch and store instruction sequence before staging
     * data. The 64 data indices are the same in every state. */
    la      $t0,.Llaunch
    la      $t1,.Lwarm_end
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop

    bnez    $a3,.Lresident
     nop
    move    $a1,$a0
.Lresident:
    move    $t0,$a1
    addiu   $t1,$a1,WINDOW_BYTES
.Linvalidate:
    cache   0x01,0($t0)
    addiu   $t0,$t0,LINE_BYTES
    bne     $t0,$t1,.Linvalidate
     nop
    sync

    move    $t0,$a1
    li      $t2,VICTIM_TAG
.Lprepare:
    sw      $t2,0($t0)
    addiu   $t0,$t0,LINE_BYTES
    bne     $t0,$t1,.Lprepare
     nop
    xori    $t2,$a3,2
    beqz    $t2,.Lprepared
     move   $t0,$a1
.Lclean:
    cache   0x19,0($t0)
    addiu   $t0,$t0,LINE_BYTES
    bne     $t0,$t1,.Lclean
     nop
.Lprepared:
    sync
    lui     $t0,0x2000
    addu    $t0,$a1,$t0
    lw      $t1,0($t0)
    lw      $t2,WINDOW_BYTES-LINE_BYTES($t0)
    sw      $t1,ALIAS_START($s1)
    sw      $t2,ALIAS_END($s1)

    .balign 32
.Llaunch:
    mfc0    $t0,$9
    move    $s4,$t0
    lw      $s5,16($s2)
    li      $t9,2000000
.Lpoll:
    mfc0    $t4,$9
    lw      $v1,16($s2)
    andi    $t1,$v1,0x3fe
    xori    $t1,$t1,HALF_LINE
    bnez    $t1,.Lnext
     andi   $t1,$s5,0x3fe
    xori    $t1,$t1,HALF_LINE-2
    beqz    $t1,.Ledge
     nop
.Lnext:
    move    $s5,$v1
    subu    $t1,$t4,$t0
    sltu    $t1,$t1,$t9
    bnez    $t1,.Lpoll
     move   $s4,$t4
    b       .Lreturn
     li     $v0,1
.Ledge:
    mfc0    $t5,$9
    sw      $s4,EDGE_LO($s1)
    sw      $t5,EDGE_HI($s1)
    sw      $s5,PREVIOUS($s1)
    sw      $v1,CURRENT($s1)
    addu    $t5,$t5,$s3
.Lawait:
    mfc0    $t4,$9
    subu    $t4,$t4,$t5
    bltz    $t4,.Lawait
     nop

    /* Five instructions per 16-byte line, with no MMIO, branches, or
     * observer memory accesses between the timestamps. The register-only
     * eight-line cut retains sensitivity to the opening halfline phase. */
    .macro stores lines
    .rept \lines
        sw      $zero,0($a0)
        sw      $zero,4($a0)
        sw      $zero,8($a0)
        sw      $zero,12($a0)
        addiu   $a0,$a0,LINE_BYTES
    .endr
    .endm

    mfc0    $t0,$9
#ifdef ZERO_FIRST_STORE
    /* Observe the first allocating store before any other store issues. */
    sw      $zero,0($a0)
    mfc0    $v1,$9
    sw      $zero,4($a0)
    sw      $zero,8($a0)
    sw      $zero,12($a0)
    addiu   $a0,$a0,LINE_BYTES
    stores  PREFIX_LINES-1
#elif defined(ZERO_VICTIM)
    stores  1
    mfc0    $v1,$9
    stores  PREFIX_LINES-1
#else
    stores  PREFIX_LINES
#endif
    mfc0    $t1,$9
    stores  WINDOW_BYTES/LINE_BYTES-PREFIX_LINES
    mfc0    $t2,$9
    lw      $t3,16($s2)
    mfc0    $t4,$9
    sw      $t0,STORE_START($s1)
    sw      $t1,FIRST_EIGHT($s1)
    sw      $t2,STORE_END($s1)
#ifdef ZERO_VICTIM
    sw      $v1,FIRST_LINE($s1)
#elif defined(ZERO_FIRST_STORE)
    sw      $v1,FIRST_STORE($s1)
#endif
    sw      $t3,END_BEAM($s1)
    sw      $t4,END_BEAM_COUNT($s1)

    /* Read the uncached target before draining its new dirty data. The
     * destination occupies just 64 indices and cannot replace itself. */
    lui     $t0,0x2000
    addu    $t0,$s0,$t0
    lw      $t1,0($t0)
    lw      $t2,WINDOW_BYTES-LINE_BYTES($t0)
    sw      $t1,TARGET_START($s1)
    sw      $t2,TARGET_END($s1)
    move    $t0,$s0
.Ldrain:
    cache   0x01,0($t0)
    addiu   $t0,$t0,LINE_BYTES
    bne     $t0,$a0,.Ldrain
     nop
    sync
    move    $v0,$zero
.Lreturn:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    jr      $ra
     addiu  $sp,$sp,48
    .balign 32
.Lwarm_end:
    .end zero_phase_work
