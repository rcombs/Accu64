#include "refill_stream_layout.h"
#include "rdram/sru_refresh_poll.inc"

    .set noreorder
    .section .rodata.refill_stream_runner,"a",@progbits
    .balign 32
    .globl accu_refill_stream_runner
accu_refill_stream_runner:
    /* a0 = data, a1 = plan, a2 = uncached sample, a3 = cached loop.
       Execute the copy immediately after the loop's scratch slot. */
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
    move    $s0,$a2
    move    $s1,$a3
    lw      $s2,PLAN_PAUSE($a1)
    lui     $s3,0xa470
    la      $s4,accu_refill_stream_armed
    lui     $t0,0x2000
    or      $s4,$s4,$t0
    lw      $s5,PLAN_PRIME($a1)
    lw      $t2,PLAN_HOT($a1)
    lw      $a2,PLAN_MASK($a1)
    lw      $a3,PLAN_INTERLEAVE($a1)
    lw      $t9,PLAN_REMOTE($a1)
    lw      $a1,PLAN_LINES($a1)

    /* All indices start invalid, including any nonmatching dirty tag. */
    move    $t0,$a0
    addiu   $t1,$a0,8192
1:  cache   0x01,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,1b
     nop
    sync
    beqz    $t2,3f
     move   $t0,$zero
2:  sll     $t1,$t0,4
    and     $t2,$t0,$t9
    sll     $t2,$t2,8
    addu    $t1,$t1,$t2
    addu    $t1,$t1,$a0
    lw      $t2,0($t1)
    bne     $t0,$a2,2b
     addiu  $t0,$t0,1
3:  addiu   $t0,$s1,STREAM_CODE_BYTES + (.Lgate - accu_refill_stream_runner)
    addiu   $t1,$s1,STREAM_CODE_BYTES + (.Lrun_end - accu_refill_stream_runner)
4:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,4b
     nop
    move    $t0,$s1
    addiu   $t1,$s1,STREAM_CODE_BYTES
5:  cache   0x14,0($t0)      /* Prime the copied template after cache setup. */
    addiu   $t0,$t0,32
    bne     $t0,$t1,5b
     nop
    sync
    b       .Lgate
     nop

    .balign 32
.Lgate:
    lw      $s6,16($s3)
    mfc0    $s7,$9
    beqz    $s2,.Lsettle
     addiu  $t2,$zero,STREAM_SETTLE
    /* Anchor short live-refill arms and pauses to a bank transition. */
.Lbank_edge:
    lw      $t3,16($s3)
    xor     $t3,$t3,$s6
    sll     $t3,$t3,15
    bltz    $t3,.Lbefore_pause
     mfc0   $t8,$9
    subu    $t3,$t8,$s7
    sltiu   $t3,$t3,STREAM_BANK_EDGE_TIMEOUT
    bnez    $t3,.Lbank_edge
     nop
    /* Preserve automatic refresh if no edge was observed. */
    b       .Lsettle
     move   $s2,$zero
.Lbefore_pause:
    bgez    $s2,.Lpause
     move   $s7,$t8
    addiu   $t2,$zero,STREAM_LIVE_SETTLE
    b       .Lsettle
     move   $s2,$zero
.Lpause:
    mfc0    $t3,$9
    subu    $t3,$t3,$t8
    sltiu   $t3,$t3,STREAM_SETTLE
    bnez    $t3,.Lbefore_pause
     lui    $t0,STREAM_RI_ENABLE >> 16
    lw      $s6,16($s3)
    mfc0    $s7,$9
    sw      $s6,0($s4)
    nor     $t0,$zero,$t0
    and     $t0,$s6,$t0
    sw      $t0,16($s3)
    sync
.Lsettle:
    mfc0    $t0,$9
6:  mfc0    $t1,$9
    subu    $t1,$t1,$t0
    sltu    $t1,$t1,$t2
    bnez    $t1,6b
     nop
    lw      $t1,16($s3)
    sw      $t1,SAMPLE_RI_DURING($s0)
    lw      $s5,0($s5)        /* Known word in a third page, shared by all arms. */
    jalr    $s1
     nop
    beqz    $s2,.Lrestored
     nop
    sw      $s6,16($s3)
    sync
    sw      $zero,0($s4)
.Lrestored:
    mfc0    $t1,$9
    lw      $t3,16($s3)
    sw      $v0,SAMPLE_START($s0)
    sw      $v1,SAMPLE_STOP($s0)
    sw      $t2,SAMPLE_HASH($s0)
    sw      $t6,SAMPLE_LAST($s0)
    sw      $t0,SAMPLE_ADDRESS($s0)
    sw      $t4,SAMPLE_WORK($s0)
    sw      $s5,SAMPLE_PRIME($s0)
    sw      $s7,SAMPLE_GATE_START($s0)
    sw      $t1,SAMPLE_GATE_END($s0)
    sw      $s6,SAMPLE_RI_BEFORE($s0)
    sw      $t3,SAMPLE_RI_AFTER($s0)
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
.Lrun_end:
    .org accu_refill_stream_runner + STREAM_RUNNER_BYTES

    .section .rodata.refill_stream_code,"a",@progbits
    .macro word off, spaced
    sll     $t7,$t2,5
    addu    $t2,$t7,$t2
    lw      $t6,\off($t0)
    .if !\spaced
    xor     $t2,$t2,$t6
    .endif
    nop
    nop
    nop
    .if \spaced
    xor     $t2,$t2,$t6
    .endif
    .endm

    /* Both templates are copied over the same cached address. Every LW,
       branch and Count read keeps its PC across the two consumers. */
    .macro body name, spaced
    .balign 32
    .globl \name,\name\()_end
\name:
    li      $t2,0x811c9dc5
    move    $t4,$zero
    mfc0    $v0,$9
    nop
.Lline\@:
    and     $t0,$t4,$a2
    and     $t1,$t0,$a3
    sll     $t1,$t1,5
    srlv    $t0,$t0,$a3
    or      $t0,$t0,$t1
    sll     $t1,$t0,4
    and     $t0,$t0,$t9
    sll     $t0,$t0,8
    addu    $t0,$t0,$t1
    addu    $t0,$t0,$a0
    word    0,\spaced
    word    4,\spaced
    word    8,\spaced
    word    12,\spaced
    addiu   $a1,$a1,-1
    bnez    $a1,.Lline\@
     addiu  $t4,$t4,1
    mfc0    $v1,$9
    jr      $ra
     nop
\name\()_end:
    .if (\name\()_end - \name) > STREAM_CODE_BYTES
    .error "Refill loop exceeds its scratch slot"
    .endif
    .endm

    body accu_refill_stream_immediate,0
    body accu_refill_stream_spaced,1

    .section .text.accu_refill_spacing_run,"ax",@progbits
    .balign 32
    .globl accu_refill_spacing_run
    .ent accu_refill_spacing_run
accu_refill_spacing_run:
    /* a0 = plan, a1 = uncached sample, a2 = entry, a3 = uncached prime. */
    addiu   $sp,$sp,-32
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    move    $s0,$a1
    move    $t5,$a3
    lw      $t2,SPACING_HOT($a0)
    lw      $a3,SPACING_JUMP($a0)
    lw      $a1,SPACING_NEXT($a0)
    lw      $a0,SPACING_FIRST($a0)

    cache   0x01,0($a0)
    cache   0x01,0($a1)
    sync
    andi    $t0,$t2,1
    beqz    $t0,1f
     andi   $t0,$t2,2
    lw      $t1,0($a0)
1:  beqz    $t0,2f
     nop
    lw      $t1,0($a1)
2:  la      $t0,.Lspacing_launch
    la      $t1,.Lspacing_run_end
3:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,3b
     nop
    la      $t0,accu_refill_spacing_code
    la      $t1,accu_refill_spacing_code_end
4:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,4b
     nop
    sync
    b       .Lspacing_launch
     nop

    .balign 32
.Lspacing_launch:
    /* Wait for a complete BANK rise with refresh running. The two
       uncached reads establish the page state before the fixed gate.
       Only registers and prefetched instructions are live here. */
    sru_refresh_poll
    beqz    $v1,.Lspacing_failed
     subu   $t1,$t7,$v0
    sltiu   $t1,$t1,96
    beqz    $t1,.Lspacing_failed
     addiu  $t9,$t7,192
    lw      $t0,0($t5)
    lw      $t8,0x800($t5)
    xor     $t8,$t8,$t0
.Lspacing_wait:
    mfc0    $t0,$9
    nop
    subu    $t0,$t0,$t9
    bltz    $t0,.Lspacing_wait
     nop
    move    $v1,$zero
    move    $t3,$zero
    jalr    $a2
     move   $t2,$zero
    sw      $v0,SPACING_START($s0)
    sw      $v1,SPACING_RETURN($s0)
    sw      $t3,SPACING_REQUEST($s0)
    sw      $t4,SPACING_STOP($s0)
    sw      $t7,SPACING_FIRST_WORD($s0)
    sw      $t5,SPACING_NEXT_WORD($s0)
    sw      $t2,SPACING_WORK($s0)
    sw      $t8,SPACING_PRIME($s0)
    subu    $v0,$v0,$t9
    b       .Lspacing_exit
     sltiu  $v0,$v0,16
.Lspacing_failed:
    move    $v0,$zero
.Lspacing_exit:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    jr      $ra
     addiu  $sp,$sp,32
    .balign 32
.Lspacing_run_end:
    .end accu_refill_spacing_run

    .balign 32
    .globl accu_refill_spacing_code,accu_refill_spacing_timed
    .globl accu_refill_spacing_next
accu_refill_spacing_code:
    /* Direct continuation without the two inner timestamp reads. */
    mfc0    $v0,$9
    lw      $t7,0($a0)
    xor     $t7,$t7,$zero
    lw      $t5,0($a1)
    xor     $t5,$t5,$zero
    mfc0    $t4,$9
    jr      $ra
     nop
    .balign 32
accu_refill_spacing_timed:
    mfc0    $v0,$9
    lw      $t7,0($a0)
    xor     $t7,$t7,$zero
    mfc0    $v1,$9
    jr      $a3
     nop
    /* Enter from the tail. Both LW instructions and every timestamp
       keep their PC as the amount of register-only work changes. */
    .rept SPACING_MAX_SLOTS
    addiu   $t2,$t2,1
    .endr
accu_refill_spacing_next:
    mfc0    $t3,$9
    lw      $t5,0($a1)
    xor     $t5,$t5,$zero
    mfc0    $t4,$9
    jr      $ra
     nop
    .balign 32
accu_refill_spacing_code_end:
