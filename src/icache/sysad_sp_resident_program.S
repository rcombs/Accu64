#include "sysad_sp_resident_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"
#include "si/si_serial_phase.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.sysad_sp_resident,"a",@progbits
    .balign 32
    .globl sps_runner, sps_body, sps_end
    .globl sps_store, sps_sync, sps_early, sps_late, sps_return, sps_ops
    .globl sps_prepare, sps_serial_reference
    .globl sps_probe_image, sps_probe_enter, sps_probe_patch, sps_probe_jump
    .globl sps_delay_loop, sps_issue_cut, sps_phase_offset, sps_serial_offset
    .globl sps_route_prefix, sps_route_jump, sps_route_cut, sps_route_return
    .globl sps_route_target_load, sps_route_prefix_load
    .globl sps_probe_target_slot, sps_probe_observer_slot, sps_gate_prefix_slot
    .globl sps_after_reference, sps_route_wait

    .macro count_three first,middle,last,gap=2
    mfc0   \first,$9
    nop
    nop
    mfc0   \middle,$9
    .rept \gap
    nop
    .endr
    mfc0   \last,$9
    .endm

    .macro record_three offset,first,middle,last
    sw     \first,\offset($s0)
    sw     \middle,\offset+4($s0)
    sw     \last,\offset+8($s0)
    .endm

sps_runner:
    daddiu $sp,$sp,-64
    sd     $ra,0($sp)
    sd     $s0,8($sp)
    sd     $s1,16($sp)
    sd     $s2,24($sp)
    sd     $s3,32($sp)
    sd     $s4,40($sp)
    sd     $s5,48($sp)
    sd     $s6,56($sp)
    move   $s0,$a0
    lw     $s1,SPS_ORIGIN($s0)
    lw     $s2,SPS_PHASE($s0)
    lw     $s3,SPS_BODY_PC($s0)
    lw     $a1,SPS_SINK($s0)
    lw     $a2,SPS_STORE_WORD($s0)
    lw     $s4,SPS_READ_ADDR($s0)
    lw     $s5,SPS_PRIME_ADDR($s0)
    li     $t0,SPS_RUNNER
    addiu  $t1,$t0,SPS_BODY_OFFSET+SPS_BODY_BYTES
.Lwarm:
    cache  0x14,0($t0)
    addiu  $t0,$t0,32
    bne    $t0,$t1,.Lwarm
     nop

    /* The live record stays in fixed cached lines. Between warming
       and the return cut there are no stack or other cached data reads. */
sps_prepare:
    sync
    bne    $a1,$s5,.Lbank
     nop
sps_serial_reference:
    /* The neutral serial reference completes before the fresh BANK
       edge. This keeps its slow reply outside the body aperture. */
    bal    .Lserial_read
     nop
    record_three SPS_REFERENCE,$t0,$t1,$t2
    sw     $s6,SPS_PRIMED($s0)
    /* Resolve the six-way opening relative to the first dependent
       reply before BANK. The poll preserves k0 and a3. */
    move   $k0,$t0
    subu   $t1,$t1,$t0
    addiu  $t1,$t1,-1
    subu   $t2,$t0,$s1
    ori    $t3,$zero,3
    divu   $zero,$t2,$t3
    mfhi   $t2
    sll    $t2,$t2,1
    addu   $t2,$t2,$t1
    subu   $t2,$s2,$t2
sps_phase_offset:
    addiu  $t2,$t2,84-SPS_SERIAL_SLOT
    ori    $t3,$zero,6
    divu   $zero,$t2,$t3
    mfhi   $t2
sps_after_reference:
    addu   $a3,$t2,$t1
.Lbank:
    sru_refresh_poll
    beqz   $v1,.Lleave
     nop
    sw     $v0,SPS_BANK($s0)
    sw     $t7,SPS_BANK+4($s0)
    lw     $t1,16($t9)
    sw     $t1,SPS_BANK+8($s0)
    lw     $s6,SPS_AGE($s0)
    beq    $a1,$s5,.Lserial_gate
     nop
.Lbank_dwell:
    mfc0   $t0,$9
    subu   $t0,$t0,$t7
    sltu   $t0,$t0,$s6
    bnez   $t0,.Lbank_dwell
     nop

    /* Last external data access before the RDRAM launch. The witness
       and store sink share a row. The gate then uses only registers. */
    lw     $s6,0($s5)
    move   $a3,$s2
    li     $t9,SPS_RUNNER
    addiu  $t9,$t9,.Lrunway-sps_runner+20
    accu_count_phase_jump $s1
.Lrunway:
    .space 20,0
    b      .Lopen
     nop
.Lserial_gate:
    /* Use the next full serial cycle after the BANK dwell, then one
       of six consecutive slots to realize the requested DPC phase.
       si_gate_count targets the first MFC0, eight clocks before the
       published opening. No device access follows the BANK read. */
    addu   $t4,$t7,$s6
    subu   $t4,$t4,$k0
    sll    $t4,$t4,1
    /* high(n * 0xaaaaaaab) >> 1 gives n / 3; shift five more
       places for n / 96. Avoid a divide in the BANK aperture. */
    li     $t3,0xaaaaaaab
    multu  $t4,$t3
    mfhi   $t3
    srl    $t3,$t3,6
    sll    $t4,$t3,6
    sll    $t3,$t3,5
    addu   $t4,$t4,$t3
sps_serial_offset:
    addiu  $t4,$t4,SPS_SERIAL_CYCLE+SPS_SERIAL_SLOT-8
    addu   $t4,$t4,$a3
    andi   $v1,$t4,1
    srl    $v0,$t4,1
    addu   $v0,$v0,$k0
    bal    .Lalign_serial
sps_gate_prefix_slot:
     nop
.Lopen:
    count_three $t0,$t1,$t2,4
    jalr   $s3
     move  $v1,$zero           /* The short serial body starts at SW. */
    count_three $t6,$t7,$t8

    /* Cut completed. Spill witnesses and drain any remaining RDRAM post
       before the final RI and content checks. */
    record_three SPS_OPEN,$t0,$t1,$t2
    record_three SPS_CLOSE,$t6,$t7,$t8
    beq    $a1,$s5,.Lserial_primed
     nop
    sw     $s6,SPS_PRIMED($s0)
.Lserial_primed:
    sw     $v0,SPS_VALUES($s0)
    sw     $v1,SPS_VALUES+4($s0)
    sw     $t5,SPS_MARKER($s0)
    lui    $t0,0xa470
    lw     $t1,16($t0)
    sw     $t1,SPS_BANK+12($s0)
    bne    $a1,$s5,.Lcheck_tags
     nop
    /* Read-only serial reference after the timed body. Both dependent
       read-return cuts use the same post-use instruction spacing. */
    bal    .Lserial_read
     nop
    record_three SPS_FOLLOWUP,$t0,$t1,$t2
    sw     $s6,SPS_FOLLOW_WORD($s0)

.Lcheck_tags:
    /* VR4300 UM §11.6. Audit the warmed cache tags before the C
       return can evict them. Save and restore the TagLo/TagHi state. */
    mfc0   $v0,$28
    mfc0   $v1,$29
    li     $t0,SPS_RUNNER
    addiu  $t1,$t0,SPS_BODY_OFFSET+SPS_BODY_BYTES
    li     $t2,((SPS_RUNNER & 0x1ffff000) >> 4) | 0x80
    li     $t3,0x0fffff80
    move   $t5,$zero
.Ltags:
    cache  0x04,0($t0)
    addiu  $t0,$t0,32
    nop
    nop
    mfc0   $t4,$28
    nop
    and    $t4,$t4,$t3
    xor    $t4,$t4,$t2
    or     $t5,$t5,$t4
    bne    $t0,$t1,.Ltags
     nop
    mtc0   $v0,$28
    mtc0   $v1,$29
    sw     $t5,SPS_TAGS($s0)
    ori    $t0,$zero,1
    sw     $t0,SPS_DONE($s0)
.Lleave:
    ld     $ra,0($sp)
    ld     $s0,8($sp)
    ld     $s1,16($sp)
    ld     $s2,24($sp)
    ld     $s3,32($sp)
    ld     $s4,40($sp)
    ld     $s5,48($sp)
    ld     $s6,56($sp)
    jr     $ra
     daddiu $sp,$sp,64
.Lalign_serial:
    si_gate_count .Lleave
.Lserial_read:
    lw     $s6,0($s5)
    or     $s6,$s6,$zero
    count_three $t0,$t1,$t2
    jr     $ra
     nop

    .org sps_runner+SPS_BODY_OFFSET
sps_body:
    /* The whole body is copied unchanged between placements. VR4300 UM
       §§4.9, 6.3.3 and 12.7.2: uncached stores can be posted, and the
       two Count brackets are outside the SP instruction stream. */
    or     $v0,$zero,$zero
    or     $v1,$zero,$zero
sps_store:
    or     $t4,$a2,$zero
sps_sync:
    /* VR4300 UM p. 524 specifies SYNC as a NOP. Patch only this
       word to compare its issue behavior at the fixed store PC. */
    nop
sps_early:
    .space 31*4,0
sps_late:
    nop
    or     $v1,$v1,$zero
sps_return:
    jr     $ra
     ori   $t5,$zero,SPS_MARK
    .org sps_body+SPS_BODY_BYTES
sps_end:
sps_ops:
    sw     $a2,0($a1)
    sync
    lw     $v0,0($s4)
    or     $v0,$v0,$zero
    lw     $v1,0($s4)

    /* Store-only visits divert the original warm runner before its
       serial reference. Untapped visits use the original image. */
sps_probe_patch:
    j      SPS_PROBE_CODE
     nop
sps_probe_jump:
    jr     $a0
     nop
sps_delay_loop:
    addiu  $t4,$zero,0
1:  addiu  $t4,$t4,-1
    bnez   $t4,1b
     nop
sps_issue_cut:
    mfc0   $v0,$9
sps_route_prefix:
    jr     $k0
     nop
sps_route_jump:
    jr     $k1
     sw    $a2,0($a1)
sps_route_cut:
    mfc0   $v0,$9
    jr     $ra
     ori   $t5,$zero,SPS_MARK
sps_route_target_load:
    lw     $k1,SPS_ROUTE_TARGET($s0)
sps_route_prefix_load:
    lw     $k0,SPS_ROUTE_PREFIX($s0)

    .balign 32
sps_probe_image:
    /* The probe's fixed cache lines are disjoint from the original
       runner. Warm this entire image before the serial reference. */
    li     $t0,SPS_PROBE_CODE
    addiu  $t1,$t0,SPS_PROBE_BYTES
1:  cache  0x14,0($t0)
    addiu  $t0,$t0,32
    bne    $t0,$t1,1b
     nop
    li     $a0,SPS_PROBE_CODE
sps_probe_observer_slot:
    addiu  $a0,$a0,sps_probe_enter-sps_probe_image
    lw     $t0,SPS_PROBE_RESUME($s0)
sps_probe_target_slot:
    lw     $t2,SPS_PROBE_DELAY($s0)
    lw     $t3,SPS_PROBE_STAMP+8($s0)
    sync
    jr     $t0
     nop

sps_probe_enter:
    /* SW, SYNC/NOP and the return to the cached probe are the only
       operations since the original opening. Run one observation
       per visit. Keep the three opening stamps in registers. */
    move   $a0,$ra
    move   $k0,$t0
    move   $k1,$t1
    move   $a3,$t2
    lw     $t3,SPS_PROBE_DELAY($s0)
    subu   $t1,$t1,$t0
    addiu  $t1,$t1,-1
    addu   $t3,$t3,$t1
    andi   $v1,$t3,1
    srl    $v0,$t3,1
    addu   $v0,$v0,$t2
    bal    .Lprobe_gate
     nop
    count_three $t4,$t6,$t7
    lw     $v0,0($s4)
    or     $v0,$v0,$zero
    record_three SPS_PROBE_STAMP,$t4,$t6,$t7
    move   $t0,$k0
    move   $t1,$k1
    move   $t2,$a3
    move   $v1,$zero
    jr     $a0
     ori   $t5,$zero,SPS_MARK
.Lprobe_gate:
    si_gate_count .Lprobe_missed
.Lprobe_missed:
    move   $v0,$zero
    move   $v1,$zero
    move   $t0,$k0
    move   $t1,$k1
    move   $t2,$a3
    jr     $a0
     move  $t5,$zero
sps_route_return:
    jr     $ra
     ori   $t5,$zero,SPS_MARK
sps_route_wait:
    /* Set a minimum separation from the previous PIF read before
       choosing a fresh BANK edge. Keep the exact serial phase gate. */
1:  mfc0   $t0,$9
    subu   $t0,$t0,$k0
    sltiu  $t0,$t0,SPS_ROUTE_QUIET
    bnez   $t0,1b
     nop
    j      SPS_RUNNER+.Lbank-sps_runner+4
     lui   $t9,0xa470
    .org sps_probe_image+SPS_PROBE_BYTES
    .set pop
