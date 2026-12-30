    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32,0

    .macro ssr_count first, second, third
    mfc0   \first,$9
    nop
    nop
    mfc0   \second,$9
    nop
    nop
    mfc0   \third,$9
    .endm

    /* Verify the warmed I tags before a C return can evict them. */
    .macro ssr_tags base, bytes, flag
    li     $t0,\base
    addiu  $t1,$t0,\bytes
    li     $t2,((\base & 0x1ffff000) >> 4) | 0x80
    li     $t3,0x0fffff80
1:  cache  0x04,0($t0)
    addiu  $t0,$t0,32
    nop
    nop
    mfc0   $k0,$28
    nop
    and    $k0,$k0,$t3
    beq    $k0,$t2,2f
     nop
    ori    $k1,$k1,\flag
2:  bne    $t0,$t1,1b
     nop
    .endm

    .globl accu_ssr_runner, accu_ssr_runner_end, accu_ssr_trap
    .globl accu_ssr_landing, accu_ssr_landing_end, accu_ssr_follow
    .globl accu_ssr_handler, accu_ssr_handler_end, accu_ssr_sync, accu_ssr_exit
    .globl accu_ssr_store, accu_ssr_alu, accu_ssr_read, accu_ssr_jr
accu_ssr_runner:
    addiu  $sp,$sp,-80
    sd     $ra,0($sp)
    sd     $s0,8($sp)
    sd     $s1,16($sp)
    sd     $s2,24($sp)
    sd     $s3,32($sp)
    sd     $s4,40($sp)
    sd     $s5,48($sp)
    sd     $s6,56($sp)
    sd     $s7,64($sp)
    move   $s0,$a0
    li     $s1,CLR_RUNNER
    addiu  $s1,$s1,accu_ssr_trap-accu_ssr_runner
    move   $s2,$a1
    move   $s3,$zero
    li     $s4,SSR_SINK
    li     $s5,SSR_WORD
    li     $s6,0xa4300004     /* MI_VERSION */
    li     $s7,CLR_RUNNER
    addiu  $s7,$s7,.Lssr_bridge-accu_ssr_runner
    move   $a2,$zero
    warm   CLR_RUNNER, (accu_ssr_runner_end-accu_ssr_runner), 32, 1
    warm   CLR_HANDLER, (accu_ssr_handler_end-accu_ssr_handler), 32, 1
    warm   0x80000180, 32, 32, 1
    warm   CLR_LIVE, SSR_LIVE_BYTES, 16

    /* Same quiet rising BANK reference as SRW1. The bracket starts
       at the previous read's opening, before either read can see it. */
    li     $t1,SSR_RI
    li     $t2,SSR_BANK
    mfc0   $t8,$9
    addiu  $t8,$t8,SSR_WAIT
    mfc0   $t6,$9
    lw     $t5,0($t1)
.Lssr_bank:
    mfc0   $t0,$9
    lw     $t7,0($t1)
    mfc0   $t3,$9
    xor    $t4,$t5,$t7
    bne    $t4,$t2,.Lssr_next
     and   $t4,$t7,$t2
    bnez   $t4,.Lssr_edge
     nop
.Lssr_next:
    subu   $t4,$t3,$t8
    bgez   $t4,.Lssr_restore
     move  $t6,$t0
    move   $t5,$t7
    .rept 32
    nop
    .endr
    b      .Lssr_bank
     nop
.Lssr_edge:
    sw     $t6,SSR_LO($s0)
    sw     $t3,SSR_HI($s0)
    sw     $t7,SSR_PRE($s0)
    addiu  $t3,$t3,SSR_AGE
.Lssr_dwell:
    mfc0   $t0,$9
    subu   $t0,$t0,$t3
    bltz   $t0,.Lssr_dwell
     nop
accu_ssr_trap:
    syscall
    b      .Lssr_restore     /* Missing exception cannot reach the landing. */
     nop

    .balign 32,0
.Lssr_bridge:
    ssr_count $t6,$t7,$t8
    /* Through here every measurement stays in registers. The RI read
       orders the posted word before the data and image audits. */
    li     $t0,SSR_RI
    lw     $t0,0($t0)
    sw     $t0,SSR_POST($s0)
    sw     $t1,SSR_STAMP+0($s0)
    sw     $t2,SSR_STAMP+4($s0)
    sw     $t3,SSR_STAMP+8($s0)
    sw     $t6,SSR_STAMP+12($s0)
    sw     $t7,SSR_STAMP+16($s0)
    sw     $t8,SSR_STAMP+20($s0)
    sw     $t4,SSR_FIRST($s0)
    sw     $t5,SSR_CUT($s0)
    sw     $v1,SSR_VALUE($s0)
    or     $a2,$a2,$s3
    sw     $a2,SSR_ROUTE($s0)
    mfc0   $t0,$12
    mfc0   $t1,$14
    sw     $t0,SSR_AFTER_SR($s0)
    sw     $t1,SSR_AFTER_EPC($s0)
    /* JR includes the independent delay slot and retains EXL through
       the measured path. Clear it only after retaining its witness. */
    andi   $t1,$t0,2
    beqz   $t1,.Lssr_audit
     xori  $t0,$t0,2
    mtc0   $t0,$12
    nop
    nop
    nop
.Lssr_audit:
    mfc0   $v0,$28
    mfc0   $v1,$29
    move   $k1,$zero
    ssr_tags CLR_RUNNER, (accu_ssr_runner_end-accu_ssr_runner), 1
    ssr_tags CLR_HANDLER, (accu_ssr_handler_end-accu_ssr_handler), 2
    ssr_tags 0x80000180, 32, 4
    mtc0   $v0,$28
    mtc0   $v1,$29
    sw     $k1,SSR_TAGS($s0)
.Lssr_restore:
    ld     $ra,0($sp)
    ld     $s0,8($sp)
    ld     $s1,16($sp)
    ld     $s2,24($sp)
    ld     $s3,32($sp)
    ld     $s4,40($sp)
    ld     $s5,48($sp)
    ld     $s6,56($sp)
    ld     $s7,64($sp)
    jr     $ra
     addiu $sp,$sp,80

    .org accu_ssr_runner+(SSR_CACHED-CLR_RUNNER)
accu_ssr_landing:
    mfc0   $t4,$9            /* First instruction at either landing. */
accu_ssr_follow:
    ori    $v1,$zero,SSR_ARRIVED
    or     $v1,$v1,$zero
    mfc0   $t5,$9            /* End cut after ALU or load and its use. */
    jr     $s7
     ori   $a2,$zero,SSR_ARRIVED << 8
    .balign 32,0
accu_ssr_landing_end:
accu_ssr_runner_end:

accu_ssr_handler:
    mfc0   $v0,$13
    andi   $k0,$v0,0x7c
    xori   $k0,$k0,0x20
    bnez   $k0,.Lssr_fault
     nop
    mfc0   $k0,$14
    bne    $k0,$s1,.Lssr_fault
     nop
    sw     $k0,SSR_TRAP_EPC($s0)
    sw     $k1,SSR_ENTRY($s0)
    sw     $v0,SSR_CAUSE($s0)
    mfc0   $k0,$12
    sw     $k0,SSR_BEFORE_SR($s0)
    /* VR4300 UM Table 19-2: program the EPC before the phase gate,
       with ample separation from the ERET that consumes it. */
    mtc0   $s2,$14
    lw     $t8,SSR_ORIGIN($s0)
    lw     $a3,SSR_PHASE($s0)
    li     $t9,CLR_HANDLER
    addiu  $t9,$t9,.Lssr_phase-accu_ssr_handler+20
    lw     $v0,16($s4)       /* Open the store target's RDRAM row. */
    sw     $v0,SSR_PRIMED($s0)
    accu_count_phase_jump $t8
.Lssr_phase:
    .space 20,0
    b      .Lssr_open
     nop
.Lssr_open:
    ssr_count $t1,$t2,$t3
    .rept SSR_PAD+1
    move   $a1,$s5            /* One slot is patched to independent SW. */
    .endr
accu_ssr_sync:
    nop
accu_ssr_exit:
    eret
     ori   $s3,$zero,SSR_DELAY /* Executes only for JR. */
    jr     $s7               /* A fall-through records a missing route. */
     nop
.Lssr_fault:
    j      inthandler
     nop
    .balign 32,0
accu_ssr_handler_end:

accu_ssr_store:
    sw     $s5,0($s4)
accu_ssr_alu:
    ori    $v1,$zero,SSR_ARRIVED
accu_ssr_read:
    lw     $v1,0($s6)
accu_ssr_jr:
    jr     $s2
    .set pop
