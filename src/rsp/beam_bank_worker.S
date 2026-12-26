#include "rsp_beam_bank.h"
#include "cpu/count_phase_gate.inc"
#include "cpu/cpu_rsp_timing.h"

    .set noreorder
    .section .rodata.rsp_beam_bank,"a",@progbits
    .balign 32
    .globl accu_bbs_worker, accu_bbs_len, accu_bbs_back, accu_bbs_loop, accu_bbs_load, accu_bbs_end
    .globl accu_bbs_limit, accu_bbs_prefix_limit
    .globl accu_bbs_previous_line, accu_bbs_edge_line
    .globl accu_bbs_warm_end, accu_bbs_pre_age, accu_bbs_exit, accu_bbr_close, accu_bbr_end, accu_bbr_register_step
    .globl accu_bbr_edge_hook, accu_bbr_precise_edge, accu_bbr_precise_end
    .globl accu_bbr_high_edge, accu_bbr_high_end

    /* a0: live record, a1: uncached CPU ring, a2: installed PC, a3: phase. */
accu_bbs_worker:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    addiu   $s7,$a2,.Lrunway-accu_bbs_worker+20
accu_bbs_warm_end:
    addiu   $t0,$a2,accu_bbs_end-accu_bbs_worker
.Lwarm:
    cache   0x14,0($a2)
    addiu   $a2,$a2,32
    bne     $a2,$t0,.Lwarm
     nop
    .irp off,0,16,32,48,64,80,96,112
    lw      $t0,\off($a0)
    .endr
    lw      $s3,BBS_ORIGIN($a0)
    lw      $s4,BBS_LENGTH($a0)
    lw      $s5,BBS_RELEASE($a0)
    lui     $s0,0xa404
    lui     $s1,0xa440
    lui     $s2,0xa470
accu_bbr_edge_hook:
    mfc0    $t5,$9
    li      $t6,2000000
    addu    $t6,$t6,$t5
.Lfind_previous:
    mfc0    $t5,$9
    lw      $t0,16($s1)
    subu    $t1,$t5,$t6
    bgez    $t1,.Ltimeout
     andi   $t0,$t0,0x3fe
accu_bbs_previous_line:
    addiu   $t0,$t0,-(BBS_LINE-2)
    bnez    $t0,.Lfind_previous
     nop
.Lfind_edge:
    move    $t7,$t5
    mfc0    $t5,$9
    lw      $t0,16($s1)
    mfc0    $s6,$9
    subu    $t1,$s6,$t6
    bgez    $t1,.Ltimeout
     andi   $t0,$t0,0x3fe
accu_bbs_edge_line:
    addiu   $t0,$t0,-(BBS_LINE-2)
    beqz    $t0,.Lfind_edge
     nop
    addiu   $t0,$t0,-2
    bnez    $t0,.Ltimeout
     nop
    sw      $t7,BBS_BEAM_LO($a0)
    sw      $s6,BBS_BEAM_HI($a0)
    mfc0    $t5,$9
    sw      $s5,16($s0)
accu_bbs_len:
    sw      $s4,8($s0)          /* Patched to NOP only for the DMA-off control. */
    sync
    mfc0    $t0,$9
    sw      $t5,BBS_OFFER($a0)
    sw      $t0,BBS_OFFER_HI($a0)
.Lwait_pre:
    mfc0    $t5,$9
    subu    $t0,$t5,$s6
accu_bbs_pre_age:
    sltiu   $t0,$t0,BBS_PRE_AGE
    bnez    $t0,.Lwait_pre
     nop

    /* RI is sampled at the endpoints, outside the CPU load loop. Two
       DRAM reads bracket MEM_ADDR so cursor updates remain visible. */
    .macro snapshot off
    mfc0    $t0,$9
    lw      $t1,16($s1)
    lw      $t2,16($s0)
    lw      $t3,4($s0)
    lw      $t4,0($s0)
    lw      $t5,4($s0)
    lw      $t6,16($s2)
    mfc0    $t7,$9
    sw      $t0,\off($a0)
    sw      $t7,\off+4($a0)
    sw      $t1,\off+8($a0)
    sw      $t2,\off+12($a0)
    sw      $t4,\off+16($a0)
    sw      $t3,\off+20($a0)
    sw      $t5,\off+24($a0)
    sw      $t6,\off+28($a0)
    .endm

    snapshot BBS_PRE
    move    $v0,$zero
    move    $t9,$s7
    accu_count_phase_jump $s3
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lopen
     move   $t4,$zero          /* The phase gate uses t4 before this point. */

    .balign 32
.Lopen:
    /* VR4300 User's Manual §§4.6.5 and 6.3.3. The Count triplet
       verifies the opening half. The measured read loop keeps the stock
       instruction order and load PC across arms and extra-clock counts. */
    mfc0    $s4,$9
    nop
    nop
    mfc0    $s5,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
    nop
    nop
    nop
accu_bbs_loop:
    andi    $t0,$v0,1023
    sll     $t0,$t0,2
    addu    $t0,$a1,$t0
accu_bbs_load:
    lw      $t1,0($t0)
    addiu   $v0,$v0,1
    xor     $t4,$t4,$t1
    mfc0    $t2,$9
    subu    $t2,$t2,$t5
accu_bbs_limit:
    sltiu   $t3,$t2,CPU_RSP_BEAM_BUDGET
accu_bbs_back:
    bnez    $t3,accu_bbs_loop
     nop
accu_bbs_exit:
    sw      $s4,BBS_OPEN($a0)
    sw      $s5,BBS_OPEN+4($a0)
.Lsave:
    sw      $t5,BBS_OPEN+8($a0)
    sw      $t2,BBS_ELAPSED($a0)
    sw      $v0,BBS_LOADS($a0)
    sw      $t4,BBS_XOR($a0)
    snapshot BBS_POST
    b       .Lreturn
     li     $v0,1
.Ltimeout:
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
accu_bbs_end:
    /* Patch template. The instruction count and Count tap stay fixed
       when the prefix visitor selects a load count instead of elapsed time. */
accu_bbs_prefix_limit:
    sltiu   $t3,$v0,0

    /* The parked ring prefix branches here only on exit. The delay slot
       still saves s5 to the warmed record. Both Count halves in the
       closed control give eight clocks from the last loop MFC0 to the
       first extra tap, including the taken redirect. See VR4300 §6.3.3. */
accu_bbr_close:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    mfc0    $t3,$9
    sw      $t0,BBR_CLOSE($a0)
    sw      $t1,BBR_CLOSE+4($a0)
    sw      $t3,BBR_CLOSE+8($a0)
    b       .Lsave
     sw     $s4,BBS_OPEN($a0)
    .balign 32
accu_bbr_end:
    /* Replacement for the tested LW in the warmed register-only delay.
       Keep the instruction and loop addresses used by the load arms. */
accu_bbr_register_step:
    or      $t1,$zero,$zero

    .balign 32
accu_bbr_precise_edge:
    /* This path uses the parked SP. The wrapper has already warmed
       the worker and the legacy record. Warm the two extension lines
       before acquiring the beam, then keep the ring untouched. */
    lw      $t0,BBR_EDGE_AGE($a0)
    lw      $t0,BBR_CAUSE_RISE($a0)
    mfc0    $t5,$9
    li      $t6,2000000
    addu    $t6,$t6,$t5
1:  lw      $t0,16($s1)
    mfc0    $s6,$9
    andi    $t0,$t0,0x3fe
    xori    $t0,$t0,BBR_PRECISE_LINE-4
    beqz    $t0,2f
     subu   $t1,$s6,$t6
    bltz    $t1,1b
     nop
    b       .Ltimeout
     nop
2:  lw      $t0,16($s1)
    mfc0    $s6,$9
    andi    $t0,$t0,0x3fe
    xori    $t0,$t0,BBR_PRECISE_LINE-2
    beqz    $t0,3f
     subu   $t1,$s6,$t6
    bltz    $t1,2b
     nop
    b       .Ltimeout
     nop

3:  sw      $zero,16($s1)       /* Acknowledge the previous VI compare. */
    lui     $t8,0xa430
    ori     $t0,$zero,0x80
    sw      $t0,12($t8)         /* VI to IP2, with CPU dispatch disabled. */
    /* This NTSC geometry takes about 2979 Count per scanline. */
    addiu   $t6,$s6,2979-104
4:  mfc0    $t0,$9
    subu    $t0,$t0,$t6
    bltz    $t0,4b
     nop
    mfc0    $t0,$9
    lw      $t1,16($s1)
    sw      $t0,BBR_CURRENT_LO($a0)
    andi    $t1,$t1,0x3fe
    xori    $t1,$t1,BBR_PRECISE_LINE-2
    bnez    $t1,.Lprecise_timeout
     addiu  $t6,$t6,256
    mfc0    $t7,$9
    mfc0    $t1,$13
    andi    $t2,$t1,0x400
    bnez    $t2,.Lprecise_timeout
     sw     $t1,BBR_CAUSE_CLEAR($a0)
    /* Count before the last clear read and after the first IP2 rise. */
5:  mfc0    $t0,$9
    mfc0    $t1,$13
    mfc0    $s6,$9
    andi    $t2,$t1,0x400
    bnez    $t2,6f
     subu   $t2,$s6,$t6
    bltz    $t2,5b
     move   $t7,$t0
    b       .Lprecise_timeout
     nop
6:  sw      $t7,BBS_BEAM_LO($a0)
    sw      $s6,BBS_BEAM_HI($a0)
    sw      $t1,BBR_CAUSE_RISE($a0)
    lw      $t1,16($s1)
    mfc0    $t0,$9
    sw      $t0,BBR_CURRENT_HI($a0)
    andi    $t1,$t1,0x3fe
    xori    $t1,$t1,BBR_PRECISE_LINE
    bnez    $t1,.Lprecise_timeout
     ori    $t0,$zero,0x40
    sw      $t0,12($t8)
    sw      $zero,16($s1)
    mfc0    $t5,$9
    sw      $s5,16($s0)
    sync
    mfc0    $t0,$9
    sw      $t5,BBS_OFFER($a0)
    sw      $t0,BBS_OFFER_HI($a0)

.Lprecise_schedule:
    lw      $t0,BBR_EDGE_AGE($a0)
    addu    $s6,$s6,$t0
    addiu   $t8,$s6,-BBR_SNAPSHOT_LEAD
7:  mfc0    $t0,$9
    subu    $t0,$t0,$t8
    bltz    $t0,7b
     nop
    snapshot BBS_PRE
    move    $v0,$zero
    /* The triplet stays in the original image. The poll plus the
       redirect to it takes 16 clocks to the final opening read. */
    addiu   $s6,$s6,-8
    addiu   $a3,$a3,4
    sltiu   $t0,$a3,6
    bnez    $t0,8f
     nop
    addiu   $a3,$a3,-6
8:  addiu   $t9,$s7,.Lprecise_runway-.Lrunway
    accu_count_phase_jump $s3
.Lprecise_runway:
    .rept 5
    nop
    .endr
    b       .Lprecise_poll
     move   $t4,$zero
    .balign 32
.Lprecise_poll:
    mfc0    $t0,$9
    nop
    subu    $t0,$t0,$s6
    nop
    bltz    $t0,.Lprecise_poll
     nop
    b       .Lopen
     nop
.Lprecise_timeout:
    ori     $t0,$zero,0x40
    sw      $t0,12($t8)
    sw      $zero,16($s1)
    b       .Ltimeout
     nop
    .balign 32
accu_bbr_precise_end:

    .set push
    .set noat
accu_bbr_high_edge:
    /* Warm every line written by the new stamps and Cause train.
       The ring and the warmed worker remain resident and untouched. */
    lw      $t0,BBR_EDGE_AGE($a0)
    lw      $t0,BBR_CAUSE_RISE($a0)
    .irp off,160,176,192,208,224,240,256
    lw      $t0,\off($a0)
    .endr
    mfc0    $t5,$9
    li      $t6,2000000
    addu    $t6,$t6,$t5
.Lhigh_find:
    lw      $t0,16($s1)
    mfc0    $s6,$9
    andi    $t0,$t0,0x3fe
    xori    $t0,$t0,BBR_PRECISE_LINE-4
    beqz    $t0,.Lhigh_arm
     subu   $t1,$s6,$t6
    bltz    $t1,.Lhigh_find
     nop
    b       .Ltimeout
     nop
.Lhigh_arm:
    /* Use the preceding compare to centre the dense train. The
       six-clock loop and Count taps match the VRW1 phase observer. */
    ori     $t0,$zero,BBR_PRECISE_LINE-2
    sw      $t0,12($s1)
    sw      $zero,16($s1)
    lui     $t8,0xa430
    ori     $t0,$zero,0x80
    sw      $t0,12($t8)
    sync
    mfc0    $t1,$13
    andi    $t1,$t1,1024
    bnez    $t1,.Lprecise_timeout
     ori    $t2,$zero,4096
.Lhigh_previous:
    mfc0    $t1,$13
    andi    $t1,$t1,1024
    bnez    $t1,.Lhigh_previous_edge
     mfc0   $v1,$9
    bnez    $t2,.Lhigh_previous
     addiu  $t2,$t2,-1
    b       .Lprecise_timeout
     nop
.Lhigh_previous_edge:
    nop
    nop
    mfc0    $v0,$9
    sw      $v1,BBR_HIGH_PREVIOUS($a0)
    sw      $v0,BBR_HIGH_PREVIOUS+4($a0)
    ori     $t0,$zero,BBR_PRECISE_LINE
    sw      $t0,12($s1)
    sw      $zero,16($s1)
    sync
    addiu   $t2,$v1,2900
.Lhigh_current:
    mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,.Lhigh_current
     nop
    mfc0    $t0,$9
    lw      $t1,16($s1)
    sw      $t0,BBR_CURRENT_LO($a0)
    andi    $t1,$t1,0x3fe
    xori    $t1,$t1,BBR_PRECISE_LINE-2
    bnez    $t1,.Lprecise_timeout
     addiu  $v1,$v1,2962
    mthi    $s7
.Lhigh_gate:
    mfc0    $v0,$9
    subu    $v0,$v0,$v1
    bltz    $v0,.Lhigh_gate
     nop
    .rept 7
    nop
    .endr
    mfc0    $s6,$9
    nop
    nop
    mfc0    $s7,$9
    .irp reg,1,2,3,6,8,9,10,11,12,13,14,15,16,17,18,20,21,24,25,26,27
    mfc0    $\reg,$13
    .endr
    sw      $s6,BBR_HIGH_STAMP($a0)
    sw      $s7,BBR_HIGH_STAMP+4($a0)
    .set off,BBR_HIGH_CAUSE
    .irp reg,1,2,3,6,8,9,10,11,12,13,14,15,16,17,18,20,21,24,25,26,27
    sw      $\reg,off($a0)
    .set off,off+4
    .endr
    lui     $s0,0xa404
    lui     $s1,0xa440
    lui     $s2,0xa470
    lui     $t8,0xa430
    lw      $s5,BBS_RELEASE($a0)
    lw      $t1,16($s1)
    mfc0    $t0,$9
    sw      $t0,BBR_CURRENT_HI($a0)
    andi    $t1,$t1,0x3fe
    xori    $t1,$t1,BBR_PRECISE_LINE
    bnez    $t1,.Lprecise_timeout
     subu   $k0,$s7,$s6
    mfhi    $s7
    ori     $t0,$zero,0x40
    sw      $t0,12($t8)
    sw      $zero,16($s1)
    mfc0    $t5,$9
    sw      $s5,16($s0)
    sync
    mfc0    $t0,$9
    sw      $t5,BBS_OFFER($a0)
    sw      $t0,BBS_OFFER_HI($a0)

    /* Convert the adjacent last-low and first-high instruction
       positions back to Count for the original snapshot gate. The
       separate raw taps retain the half-Count difference. */
    addiu   $t2,$zero,BBR_HIGH_SAMPLES
    addiu   $t3,$a0,BBR_HIGH_CAUSE
    addiu   $k0,$k0,2
.Lhigh_find_ip2:
    lw      $t1,0($t3)
    andi    $t4,$t1,1024
    bnez    $t4,.Lhigh_ip2
     addiu  $k0,$k0,1
    addiu   $t2,$t2,-1
    bnez    $t2,.Lhigh_find_ip2
     addiu  $t3,$t3,4
    b       .Lprecise_timeout
     nop
.Lhigh_ip2:
    addiu   $t4,$t2,-BBR_HIGH_SAMPLES
    beqz    $t4,.Lprecise_timeout
     nop
    lw      $t4,-4($t3)
    sw      $t4,BBR_CAUSE_CLEAR($a0)
    sw      $t1,BBR_CAUSE_RISE($a0)
    addiu   $t4,$k0,-1
    srl     $t4,$t4,1
    addu    $t4,$t4,$s6
    sw      $t4,BBS_BEAM_LO($a0)
    srl     $k0,$k0,1
    addu    $s6,$s6,$k0
    sw      $s6,BBS_BEAM_HI($a0)
    b       .Lprecise_schedule
     nop
    .set pop
    .balign 32
accu_bbr_high_end:
