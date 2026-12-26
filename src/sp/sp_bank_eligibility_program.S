#include "sp_dma_response.h"
#include "sp_bank_eligibility_layout.h"
#include "dcache/dcache_index_rsp_layout.h"

    .set push
    .set noreorder
    .set noat

/* Keep the #1508 program and its IMEM offsets. Each overlay owns its
   own image so their runtime installation is independent. */
#define sp_response_address sbe_rsp
#define sp_response_address_early sbe_rsp_early
#define sp_response_address_offer sbe_rsp_offer
#define sp_response_address_slots sbe_rsp_slots
#define sp_response_address_end sbe_rsp_end
#include "sp_dma_response_address_image.inc"

    .section .rodata.sp_bank_eligibility,"a",@progbits
    .balign 16
    .globl sbe_rsp_marker, sbe_rsp_marker_init, sbe_rsp_wait, sbe_rsp_wait_end
sbe_rsp_marker_init:
    ori     $14,$zero,0x10      /* SP_STATUS.SET_INTR */
sbe_rsp_marker:
    mtc0    $14,$4
sbe_rsp_wait:
    mfc0    $12,$6              /* SGI RSP Programmer's Guide, DMA_BUSY. */
    bnez    $12,sbe_rsp_wait
     nop
    mtc0    $14,$4
sbe_rsp_wait_end:

    .balign 32
    .globl sbe_cpu, sbe_cpu_end, sbe_release_pc
    .globl sbe_cause_setup, sbe_cause_open, sbe_cause_branch, sbe_grid_runway_end, sbe_grid_positive
    .globl sbp_warm_end, sbp_launch, sbp_release_word, sbp_tail, sbp_terminal
sbe_cpu:
    /* a0 capture, a1 target offset, a2 new BANK bit, a3 installed image. */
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
sbp_warm_end:
    addiu   $t0,$a3,SBE_CPU_BYTES
1:  cache   0x14,0($a3)
    addiu   $a3,$a3,32
    bne     $a3,$t0,1b
     nop
    sync
    move    $s0,$a0
    move    $s1,$a1
    move    $s2,$a2
    lui     $s3,0xa470
    lui     $s4,1               /* RI BANK mask. */
    mfc0    $s6,$9
    lw      $s5,16($s3)
    ori     $s7,$zero,SBE_LIMIT
    addu    $s7,$s7,$s6

    /* The first and third pre-edges have the target polarity. */
.Lalign:
    bal     .Ledge
     nop
    and     $t3,$t1,$s4
    bne     $t3,$s2,.Lalign
     nop
    addiu   $a3,$s0,SBE_PRE
    addiu   $a2,$a3,SBE_PREFETCH*12
    b       .Lpre_save
     nop
.Lpre:
    bal     .Ledge
     nop
.Lpre_save:
    sw      $t0,0($a3)
    sw      $t2,4($a3)
    sw      $t1,8($a3)
    addiu   $a3,$a3,12
    bne     $a3,$a2,.Lpre
     nop
    addiu   $s1,$s1,SBE_REFRESH_PERIOD-SBE_RELEASE_LEAD
    addu    $s1,$s1,$t2
sbp_launch:
    sync
    lui     $t7,0xa404
sbp_release_word:
    ori     $t8,$zero,1          /* SP_STATUS.CLEAR_HALT only. */
.Lrelease_poll:
    mfc0    $t0,$9
    subu    $t0,$t0,$s1
    bltz    $t0,.Lrelease_poll
     nop
.Lrelease_stamp:
    mfc0    $t4,$9
sbe_release_pc:
    sw      $t8,16($t7)
    sync
    mfc0    $t5,$9
sbp_tail:
    addiu   $t6,$t5,SBE_QUIET_TAIL
sbe_cause_setup:
    move    $t8,$t4

.Linterrupt:
sbe_cause_open:
    /* VR4300 UM §§6.3.3 and 6.3.6. The two Count reads are two
       CPU clocks apart. A negative iteration issues eight clocks. */
    mfc0    $t0,$9
    mfc0    $t1,$13
    mfc0    $t2,$9
    andi    $t3,$t1,0x400
sbe_cause_branch:
    bnez    $t3,.Lquiet
     subu   $t3,$t2,$t6
    bltz    $t3,.Linterrupt
     move   $t8,$t0
    move    $t2,$zero
    b       .Lterminal
     move   $t1,$zero
.Lquiet:
    mfc0    $t0,$9
    subu    $t0,$t0,$t6
    bltz    $t0,.Lquiet
     nop

.Lterminal:
sbp_terminal:
    sw      $s1,SBE_GATE($s0)
    sw      $t4,SBE_RELEASE($s0)
    sw      $t5,SBE_RELEASE+4($s0)
    sw      $t8,SBE_IRQ($s0)
    sw      $t2,SBE_IRQ+4($s0)
    sw      $t1,SBE_CAUSE($s0)
    /* RI observations resume only once SP is halted with no DMA. */
    lw      $t0,16($t7)
    andi    $t0,$t0,13
    xori    $t0,$t0,1
    bnez    $t0,.Lreturn
     ori    $t1,$zero,1
    sw      $t1,SBE_STAGE($s0)
    mfc0    $s6,$9
    lw      $s5,16($s3)
    mfc0    $t2,$9
    sw      $s6,SBE_POST_FIRST($s0)
    sw      $t2,SBE_POST_FIRST+4($s0)
    sw      $s5,SBE_POST_FIRST+8($s0)
    ori     $s7,$zero,SBE_LIMIT
    addu    $s7,$s7,$s6
    addiu   $a3,$s0,SBE_POST
    addiu   $a2,$a3,SBE_POSTFETCH*12
.Lpost:
    bal     .Ledge
     nop
    sw      $t0,0($a3)
    sw      $t2,4($a3)
    sw      $t1,8($a3)
    addiu   $a3,$a3,12
    bne     $a3,$a2,.Lpost
     nop
    ori     $t1,$zero,2
    sw      $t1,SBE_STAGE($s0)
.Lreturn:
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

    /* RFH1 edge convention: previous read opening through the
       first read closing with new BANK. Neither read is in the trial. */
.Ledge:
    mfc0    $t3,$9
    lw      $t1,16($s3)
    mfc0    $t2,$9
    xor     $t0,$s5,$t1
    and     $t0,$t0,$s4
    bnez    $t0,.Lfound
     move   $t0,$s6
    move    $s6,$t3
    subu    $t0,$t2,$s7
    bltz    $t0,.Ledge
     move   $s5,$t1
    b       .Lreturn
     nop
.Lfound:
    move    $s5,$t1
    jr      $ra
     move   $s6,$t3

    /* The grid branches out from the original move. The original
       Count read is its delay slot. The round trip adds three CPU
       clocks plus the selected NOPs before the original polling PC. */
    .space SBE_GRID_RUNWAY_NOPS*4,0
sbe_grid_runway_end:
    b       .Linterrupt
     move   $t8,$t4

sbe_grid_positive:
    move    $t9,$t0
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t6
    bltz    $t0,1b
     nop
    sw      $t9,SBE_GRID_POS_OPEN($s0)
    b       .Lterminal
     nop

    .globl swb_align_cause
swb_align_cause:
    /* Keep the Count interlock explicit. The nine-clock loop walks
       both Count half-cycles until Count matches the release modulo
       four. The first poll opens eight clocks after the matched read. */
    ori     $t9,$zero,8
1:  mfc0    $t0,$9
    nop
    subu    $t3,$t0,$t4
    andi    $t3,$t3,3
    beqz    $t3,2f
     addiu  $t9,$t9,-1
    nop
    bnez    $t9,1b
     nop
    move    $t8,$t4
    move    $t1,$zero
    b       .Lquiet
     move   $t2,$zero
2:  b       .Linterrupt
     move   $t8,$t4

    .globl swr_align_release
swr_align_release:
    /* The patched launch enters with the original SP base in t7.
       Approach the deadline first, then finish with one Count-derived
       lead-in. The polling cadence does not select the release phase.
       Both arms rejoin at the original release stamp and HALT store. */
    lw      $t6,SBE_STAGE($s0)
    sync
    ori     $t8,$zero,1
    addu    $t6,$t6,$s1
    addiu   $t6,$t6,2
    addiu   $t5,$s1,-16
    bal     1f
     nop
1:  addiu   $t9,$ra,.Lswr_pad_end-1b
2:  mfc0    $t0,$9
    nop
    subu    $t0,$t0,$t5
    bltz    $t0,2b
     nop

    /* The reads three CPU clocks apart expose the second Count half.
       The fixed path from the second read to the release stamp is
       seventeen clocks, plus the selected NOPs. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    subu    $t2,$t1,$t0
    subu    $t3,$t6,$t1
    andi    $t2,$t2,1
    sll     $t3,$t3,1
    subu    $t3,$t3,$t2
    addiu   $t3,$t3,-17
    sltiu   $t1,$t3,32
    beqz    $t1,.Lreturn
     sll    $t3,$t3,2
    subu    $t9,$t9,$t3
    jr      $t9
     nop
    .rept 32
    nop
    .endr
.Lswr_pad_end:
    b       .Lrelease_stamp
     nop
    .org sbe_cpu+SBE_CPU_BYTES
sbe_cpu_end:

    .globl sbp_prime, sbp_prime_lw, sbp_prime_sham, sbp_wait, sbp_record
    .globl sbp_release_word_1508, sbp_cpu_end
sbp_prime:
    lw      $a2,SBP_PRIME_ADDR($s0)
    addiu   $a3,$s1,-SBP_PRIME_LEAD
    sync
1:  mfc0    $t0,$9
    subu    $t0,$t0,$a3
    bltz    $t0,1b
     nop
    mfc0    $v0,$9
sbp_prime_lw:
    lw      $a0,0($a2)
    mfc0    $v1,$9
    b       sbp_launch+4
     nop
sbp_prime_sham:
    move    $a0,$zero
sbp_release_word_1508:
    ori     $t8,$zero,INDEX_RSP_RELEASE

sbp_wait:
    /* The original #1508 counted tail, from the post-SYNC Count.
       Sample Cause only after BREAK is expected to have finished. */
1:  mfc0    $t2,$9
    subu    $t3,$t2,$t5
    sltiu   $t3,$t3,RESPONSE_FINISH_WAIT
    bnez    $t3,1b
     nop
    mfc0    $t8,$9
    mfc0    $t1,$13
    mfc0    $t2,$9
    b       .Lterminal
     nop

sbp_record:
    sw      $s1,SBE_GATE($s0)
    sw      $v0,SBP_PRIME_OPEN($s0)
    sw      $v1,SBP_PRIME_CLOSE($s0)
    sw      $a0,SBP_PRIME_VALUE($s0)
    b       sbp_terminal+8
     nop

    .globl sbp_condition, sbp_condition_record
sbp_condition:
    /* After the RI poll and its witness stores, establish the same
       displaced page in every publication visit. No sample stores
       occur between this load and the optional prime. */
    addiu   $a3,$s1,-SBP_CONDITION_LEAD
    li      $a2,SBP_DISPLACED_BUS
    sync
1:  mfc0    $t0,$9
    subu    $t0,$t0,$a3
    bltz    $t0,1b
     nop
    mfc0    $s2,$9
    lw      $a1,0($a2)
    mfc0    $s7,$9
    b       sbp_prime
     nop
sbp_condition_record:
    sw      $s2,SBP_CONDITION_OPEN($s0)
    sw      $s7,SBP_CONDITION_CLOSE($s0)
    b       sbp_record
     sw     $a1,SBP_CONDITION_VALUE($s0)
    .org sbe_cpu+SBP_CPU_BYTES
sbp_cpu_end:
    .set pop
