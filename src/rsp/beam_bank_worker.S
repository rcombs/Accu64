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
