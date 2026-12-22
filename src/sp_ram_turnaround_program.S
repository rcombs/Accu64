#include "rdram_fixtures.h"
#include "sp_ram_turnaround_layout.h"

    .set push
    .set noreorder
    .section .rodata.sp_ram_turnaround,"a",@progbits
    .balign 32
    .globl srt_body,srt_templates
srt_body:
    lw      $t0,SRT_ROUNDS($a0)
    lw      $t2,SRT_EXPECTED($a0)
    li      $a1,SRT_DATA
    li      $t4,SRT_START_WORD
    li      $t5,SRT_TAIL_FIRST
    li      $t6,SRT_TAIL_LAST
    li      $t7,SRT_ALU_WORD
    or      $v0,$zero,$zero
    or      $v1,$zero,$zero
    .org srt_body + SRT_LOOP - 8
    mfc0    $a2,$9
     nop
    .org srt_body + SRT_LOOP
1:
    /* First SW, four movable ALU slots and three more memory slots.
       The target and branch delay slot stay put across all treatments. */
    .rept 4 + SRT_GAP_SLOTS
    nop
    .endr
    xor     $t9,$t3,$t2
    or      $v0,$v0,$t9
    addiu   $t0,$t0,-1
    bnez    $t0,1b
     nop
    mfc0    $a3,$9
    sync
    mfc0    $t8,$9
    /* VR4300 manual ch. 16, SYNC, and §4.9. Timestamp the independent
       ordered load and its dependent consume after the SYNC marker. */
    lw      $t9,4($a1)
    or      $t9,$t9,$zero
    mfc0    $t1,$9
    sw      $a2,SRT_OPEN($a0)
    sw      $a3,SRT_CLOSE($a0)
    sw      $t8,SRT_SYNCED($a0)
    sw      $t1,SRT_DRAINED($a0)
    sw      $t3,SRT_LAST($a0)
    sw      $v0,SRT_MISMATCH($a0)
    sw      $v1,SRT_MOVED($a0)
    jr      $ra
     sw     $t9,SRT_DRAIN_WORD($a0)
    .org srt_body + SRT_CODE_BYTES

srt_templates:
    or      $zero,$a1,$t4
    sw      $t4,4($a1)
    or      $t3,$t7,$zero
    lw      $t3,4($a1)
    lw      $t3,8($a1)
    or      $zero,$a1,$t5
    sw      $t5,0($a1)
    or      $zero,$a1,$t6
    sw      $t6,0($a1)
    addiu   $v1,$v1,1

    .balign 32
    .globl srt_phase_launch
srt_phase_launch:
    /* a0: SP plan, a2: installed body, a3: SP edge record. */
    lui     $t0,%hi(SRT_PHASE_LAUNCH)
    addiu   $t1,$t0,SRT_PHASE_LAUNCH_BYTES
.Lsrt_warm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lsrt_warm
     nop
    sync
    lui     $t9,0xa470
    lui     $a1,1
    mfc0    $t0,$9
    lw      $t2,16($t9)
    addiu   $t6,$t0,16000
.Lsrt_first_edge:
    mfc0    $t3,$9
    lw      $t4,16($t9)
    mfc0    $t1,$9
    nor     $t7,$t2,$zero
    and     $t7,$t7,$t4
    and     $t7,$t7,$a1
    bnez    $t7,.Lsrt_refine
     subu   $t7,$t1,$t6
    or      $t0,$t3,$zero
    bltz    $t7,.Lsrt_first_edge
     or     $t2,$t4,$zero
    b       .Lsrt_no_phase
     nop
.Lsrt_refine:
    addiu   $k0,$a3,SRT_EDGE_TRACE
    sw      $t0,0($k0)
    sw      $t1,4($k0)
    sw      $t4,8($k0)
    addiu   $k0,$k0,12
    ori     $k1,$zero,SRT_TRACE_COUNT-1
    or      $v0,$t0,$zero
    or      $v1,$t1,$zero
    or      $t8,$t1,$zero
.Lsrt_opportunity:
    /* Start each burst before the next predicted change and vary its
       poll phase. Only actual old/new BANK reads constrain the phase. */
    addiu   $t6,$t1,2915
    sll     $t7,$k1,1
    addu    $t6,$t6,$t7
.Lsrt_burst_gate:
    mfc0    $t7,$9
    subu    $t7,$t7,$t6
    bltz    $t7,.Lsrt_burst_gate
     nop
    mfc0    $t0,$9
    lw      $t2,16($t9)
    xor     $t7,$t2,$t4
    and     $t7,$t7,$a1
    bnez    $t7,.Lsrt_no_phase
     addiu  $t6,$t0,16000
.Lsrt_poll:
    mfc0    $t3,$9
    lw      $t4,16($t9)
    mfc0    $t1,$9
    xor     $t7,$t2,$t4
    and     $t7,$t7,$a1
    bnez    $t7,.Lsrt_witness
     subu   $t7,$t1,$t6
    bltz    $t7,.Lsrt_poll
     or     $t0,$t3,$zero
    b       .Lsrt_no_phase
     nop
.Lsrt_witness:
    sw      $t0,0($k0)
    sw      $t1,4($k0)
    sw      $t4,8($k0)
    /* A transition can skip a horizontal opportunity. Translate each
       actual bracket to the first opportunity before intersecting them.
       At 3094 VI clocks per line, 14896/5 is 2979.2 CP0 Count. */
    subu    $t7,$t1,$t8
    addiu   $t7,$t7,1489
    ori     $t6,$zero,2979
    divu    $zero,$t7,$t6
    ori     $t6,$zero,14896
    mflo    $t7
    ori     $t5,$zero,5
    nop
    multu   $t7,$t6
    mflo    $t7
    nop
    nop
    divu    $zero,$t7,$t5
    mflo    $t5
    subu    $t7,$t0,$t5
    addiu   $t7,$t7,-2
    subu    $t6,$v0,$t7
    bgez    $t6,.Lsrt_upper
     nop
    or      $v0,$t7,$zero
.Lsrt_upper:
    subu    $t7,$t1,$t5
    addiu   $t7,$t7,2
    subu    $t6,$t7,$v1
    bgez    $t6,.Lsrt_span
     nop
    or      $v1,$t7,$zero
.Lsrt_span:
    subu    $t7,$v1,$v0
    blez    $t7,.Lsrt_no_phase
     addiu  $k1,$k1,-1
    bnez    $k1,.Lsrt_opportunity
     addiu  $k0,$k0,12
    addu    $v0,$v0,$t5
    addiu   $v0,$v0,-2
    addu    $v1,$v1,$t5
    addiu   $v1,$v1,2
    subu    $t7,$v0,$t0
    bgez    $t7,.Lsrt_current_high
     nop
    or      $v0,$t0,$zero
.Lsrt_current_high:
    subu    $t7,$t1,$v1
    bgez    $t7,.Lsrt_ready
     nop
    or      $v1,$t1,$zero
.Lsrt_ready:
    subu    $t7,$v1,$v0
    blez    $t7,.Lsrt_no_phase
     lw     $t8,0($a3)
    sw      $v0,SRT_EDGE_LO($a3)
    sw      $v1,SRT_EDGE_HI($a3)
    sw      $t4,SRT_EDGE_BANK($a3)
    srl     $t7,$t7,1
    addu    $t6,$v0,$t7
    addu    $t6,$t6,$t8
    lui     $t5,%hi(SRT_PHASE_LAUNCH)
    addiu   $t5,$t5,(SRT_PHASE_LAUNCH & 0xffff) + (.Lsrt_launch_sled - srt_phase_launch)
    sync
.Lsrt_launch_gate:
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    subu    $t7,$t4,$t6
    bltz    $t7,.Lsrt_launch_gate
     nop
    /* Measure the Count half and subtract the late poll's elapsed CPU
       clocks by skipping that many NOPs in the fixed dispatch. */
    subu    $t4,$t4,$t3
    ori     $t3,$zero,2
    subu    $t4,$t3,$t4
    sll     $t7,$t7,1
    addu    $t7,$t7,$t4
    sltiu   $t3,$t7,16
    beqz    $t3,.Lsrt_missed_launch
     sll    $t7,$t7,2
    addu    $t5,$t5,$t7
    jr      $t5
     nop
.Lsrt_launch_sled:
    .rept 16
    nop
    .endr
    jr      $a2
     or     $a1,$zero,$zero
.Lsrt_missed_launch:
    sw      $zero,SRT_EDGE_BANK($a3)
.Lsrt_no_phase:
    jr      $ra
     nop
    .org srt_phase_launch + SRT_PHASE_LAUNCH_BYTES
    .set pop
