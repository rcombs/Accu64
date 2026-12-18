#include "rdp_loadblock_pressure_layout.h"
#include "rdp_sustained_rsp_layout.h"

#ifdef ACCU_LCP_CPU_SPACING
#define REPEAT_LW .Lrepeat
#else
#define REPEAT_LW accu_lcp_cpu_lw
#endif

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_lcp_cpu, accu_lcp_cpu_end, accu_lcp_end_offer, accu_lcp_cpu_lw
accu_lcp_cpu:
    addiu   $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $fp,64($sp)
    sd      $gp,72($sp)
    move    $s0,$a0
    move    $t0,$a1
    addiu   $t1,$a1,accu_lcp_cpu_end-accu_lcp_cpu
1:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
#ifdef ACCU_LCP_CPU_SPACING
     lw     $v0,LCP_PLAN_PERIOD($s0)
#else
     nop
#endif
    lw      $s3,LCP_PLAN_FIRST($s0)
    lw      $t2,LCP_PLAN_SECOND($s0)
    lw      $t0,0($s3)
    lw      $t0,0($t2)
    cache   0x05,0($s3)
    nop
    nop
    mfc0    $t0,$28
    cache   0x05,0($t2)
    nop
    nop
    mfc0    $t1,$28
    sw      $t0,LCP_OPEN_TAG($s0)
    sw      $t1,LCP_OPEN_TAG+4($s0)

    lui     $t9,0xa440
    lui     $t7,%hi(LCP_EDGE_LIMIT)
    addiu   $t7,$t7,%lo(LCP_EDGE_LIMIT)
    mfc0    $t6,$9
    mfc0    $t0,$9
    lw      $t2,16($t9)
2:
    mfc0    $t1,$9
    lw      $t3,16($t9)
    mfc0    $t4,$9
    andi    $t5,$t2,0x3fe
    xori    $t5,$t5,LCP_LINE-2
    bnez    $t5,3f
     andi   $t5,$t3,0x3fe
    xori    $t5,$t5,LCP_LINE
    beqz    $t5,4f
     nop
3:
    subu    $t5,$t4,$t6
    sltu    $t5,$t5,$t7
    move    $t2,$t3
    bnez    $t5,2b
     move   $t0,$t1
    b       .Lreturn
     nop
4:
    sw      $t2,LCP_EDGE($s0)
    sw      $t3,LCP_EDGE+4($s0)
    sw      $t0,LCP_EDGE+8($s0)
    sw      $t4,LCP_EDGE+12($s0)
    addiu   $s1,$t4,LCP_END_AGE
#ifdef ACCU_LCP_SP_PLACEMENT
    .globl accu_lcp_cpu_deadline
accu_lcp_cpu_deadline:
#endif
    addiu   $s2,$t4,LCP_STOP_AGE
    lw      $s5,LCP_PLAN_END($s0)
    lw      $s6,LCP_PLAN_WATCH($s0)
    lw      $s7,LCP_PLAN_MASK($s0)
    lw      $fp,LCP_PLAN_MATCH($s0)
    lw      $gp,LCP_PLAN_DELAY($s0)
    addu    $gp,$gp,$s1
    lui     $t9,0xa410
    lui     $t7,0xa404
    ori     $t6,$zero,1
5:
    mfc0    $t0,$9
    subu    $t1,$t0,$s1
    bltz    $t1,5b
     nop
accu_lcp_end_offer:
    sw      $s5,4($t9)
    mfc0    $t1,$9
    addiu   $s1,$s1,LCP_SP_AGE-LCP_END_AGE
6:
    mfc0    $t2,$9
    subu    $t8,$t2,$s1
    bltz    $t8,6b
     nop
    sw      $t6,16($t7)
    mfc0    $t6,$9
    move    $s4,$zero
    move    $t3,$zero
    move    $t4,$zero
    move    $t5,$zero
    move    $a1,$zero
    move    $a2,$zero
    move    $a3,$zero
    mfc0    $s5,$9

    /* Keep the opening stamps in registers through the first eight loads.
       The four fixed stores run once per arm, at identical instruction slots. */
accu_lcp_cpu_lw:
    .rept LCP_LW_PER_BLOCK
    lw      $s3,0($s3)
    .endr
    bnez    $s4,7f
     addiu  $s4,$s4,1
    sw      $t0,LCP_OFFER($s0)
    sw      $t1,LCP_OFFER+4($s0)
    sw      $t2,LCP_RELEASE($s0)
    sw      $t6,LCP_RELEASE+4($s0)
7:
    mfc0    $t8,$9
    subu    $t9,$t8,$s2
    bgez    $t9,.Lfinish
     nop
    beqz    $s6,REPEAT_LW
     subu   $t9,$t8,$gp
    bltz    $t9,REPEAT_LW
     addiu  $t9,$t8,LCP_SAMPLE_STEP
    mfc0    $t0,$9
    lw      $t1,0($s6)
    mfc0    $t2,$9
    and     $t6,$t1,$s7
    bne     $t6,$fp,8f
     move   $gp,$t9
    move    $a1,$t0
    move    $a2,$t1
    move    $a3,$t2
    b       REPEAT_LW
     move   $s6,$zero
8:
    move    $t3,$t0
    move    $t4,$t1
    b       REPEAT_LW
     move   $t5,$t2
.Lfinish:
    sw      $s5,LCP_CPU($s0)
    sw      $t8,LCP_CPU+4($s0)
    sw      $s4,LCP_CPU+8($s0)
    sw      $s3,LCP_CPU+12($s0)
    sw      $t3,LCP_NEGATIVE($s0)
    sw      $t4,LCP_NEGATIVE+4($s0)
    sw      $t5,LCP_NEGATIVE+8($s0)
    sw      $a1,LCP_POSITIVE($s0)
    sw      $a2,LCP_POSITIVE+4($s0)
    sw      $a3,LCP_POSITIVE+8($s0)
    lw      $t2,LCP_PLAN_SECOND($s0)
    cache   0x05,0($s3)
    nop
    nop
    mfc0    $t0,$28
    cache   0x05,0($t2)
    nop
    nop
    mfc0    $t1,$28
    sw      $t0,LCP_CLOSE_TAG($s0)
    sw      $t1,LCP_CLOSE_TAG+4($s0)
    ori     $t0,$zero,1
    sw      $t0,LCP_STAGE($s0)
.Lreturn:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $fp,64($sp)
    ld      $gp,72($sp)
    jr      $ra
     addiu  $sp,$sp,80
#ifdef ACCU_LCP_CPU_SPACING
.Lrepeat:
    beqz    $v0,accu_lcp_cpu_lw
     ori    $t9,$zero,1
    bne     $s4,$t9,.Lpace
     nop
    addu    $v1,$s5,$v0
.Lpace:
    mfc0    $t8,$9
    subu    $t9,$t8,$s2
    bgez    $t9,.Lfinish
     subu   $t9,$t8,$v1
    bltz    $t9,.Lpace
     nop
    b       accu_lcp_cpu_lw
     addu   $v1,$t8,$v0
#endif
    .balign 32,0
accu_lcp_cpu_end:

    .balign 16
    .globl accu_lcp_rsp, accu_lcp_rsp_offer, accu_lcp_rsp_break, accu_lcp_rsp_end
accu_lcp_rsp:
    lw      $s0,LCP_SP_ARG_DRAM($zero)
    lw      $s1,LCP_SP_ARG_LOCAL($zero)
    lw      $s2,LCP_SP_ARG_LEN($zero)
    lw      $s3,LCP_SP_ARG_STRIDE($zero)
#ifdef ACCU_LCP_CADENCE
    move    $s4,$zero
#else
    ori     $s4,$zero,LCP_SP_COUNT
#endif
    move    $s5,$zero
    move    $s6,$zero
    move    $s7,$zero
    ori     $t3,$zero,0x400 /* SET_SIG0 */
#ifdef ACCU_LCP_CADENCE
    .macro cadence_slot
    mtc0    $s1,$0
    mtc0    $s0,$1
    nop                     /* RD_LEN at the same PC for this slot in every arm. */
    .word   0x0c000000 | ((SCA_RSP_PC + (.Lslot_body - accu_lcp_rsp)) / 4)
     addiu  $s4,$s4,0       /* Patched to count an active read. */
    addiu   $s0,$s0,0       /* Advance the donor only after an active read. */
    .endm

    .globl accu_lcp_rsp_first
accu_lcp_rsp_first:
    .rept LCP_SP_COUNT
    cadence_slot
    .endr
    .set accu_lcp_rsp_offer,accu_lcp_rsp_first+8
    sw      $s5,LCP_SP_DONE($zero)
    sw      $s6,LCP_SP_SUM($zero)
    sw      $s7,LCP_SP_OVERRUN($zero)
    sw      $s4,LCP_SP_READS($zero)
accu_lcp_rsp_break:
    break   0
     nop
.Lslot_body:
    bnez    $s5,.Lrunway
     ori    $t0,$zero,LCP_SP_RUNWAY-1
    mtc0    $t3,$4
#else
.Ldescriptor:
    mtc0    $s1,$0
    mtc0    $s0,$1
accu_lcp_rsp_offer:
    nop                     /* MTC0 s2,RD_LEN, WR_LEN or same-slot NOP. */
    bnez    $s5,.Lrunway
     ori    $t0,$zero,LCP_SP_RUNWAY
    mtc0    $t3,$4
#endif
.Lrunway:
    addiu   $t0,$t0,-1
    bnez    $t0,.Lrunway
     nop
.Lbusy:
    mfc0    $t1,$6
    beqz    $t1,.Ldrain
     nop
    b       .Lbusy
     addiu  $s7,$s7,1
.Ldrain:
    lw      $t2,SCA_RSP_READ_LOCAL($zero)
    addiu   $s5,$s5,1
    addu    $s6,$s6,$t2
#ifdef ACCU_LCP_CADENCE
    jr      $ra
     nop
#else
    bne     $s5,$s4,.Ldescriptor
     addu   $s0,$s0,$s3
    sw      $s5,LCP_SP_DONE($zero)
    sw      $s6,LCP_SP_SUM($zero)
    sw      $s7,LCP_SP_OVERRUN($zero)
accu_lcp_rsp_break:
    break   0
     nop
#endif
accu_lcp_rsp_end:
    .set pop
