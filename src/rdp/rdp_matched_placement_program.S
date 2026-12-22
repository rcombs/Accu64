#include "rdp_matched_placement_layout.h"
#include "rdp_fetch_program.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.80.matched_placement_image,"a",@progbits
    .balign 32
    .globl accu_matched_placement_image
accu_matched_placement_image:
    /* This image includes alignment, all observation paths and the return. */
    addiu   $sp,$sp,-48
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    or      $t9,$ra,$zero
    bgezal  $zero,1f
     nop
1:  addiu   $t0,$ra,.Lclock_begin-1b
    addiu   $t1,$ra,.Lclock_end-1b
    or      $ra,$t9,$zero
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    sltu    $t2,$t0,$t1
    bnez    $t2,2b
     nop

    .balign 32
.Lclock_begin:
    or      $s1,$a0,$zero
    lui     $s2,0xa410
    lui     $s3,0xa430
    lui     $s4,0xa404
    lui     $t8,0xa440
    li      $t9,RDP_FETCH_END_LIMIT
    lw      $t6,MCP_FROM($s1)
    lw      $t7,MCP_RELEASE_CMD($s1)
    mfc0    $t5,$9
    ori     $t4,$zero,MCP_BEAM_LINE
.Lline:
    mfc0    $t0,$9
    lw      $t2,16($t8)
    subu    $t0,$t0,$t5
    sltu    $t0,$t0,$t9
    beqz    $t0,.Lreturn
     andi   $t3,$t2,0x3fe
    bne     $t3,$t4,.Lline
     nop

    mfc0    $s0,$9
    mfc0    $t0,$9
    sw      $t6,0($s2)
    sync
    mfc0    $t1,$9
    mfc0    $t3,$9
    sw      $t7,16($s4)
    sync
    mfc0    $t4,$9
    subu    $t0,$t0,$s0
    subu    $t1,$t1,$s0
    subu    $t3,$t3,$s0
    subu    $t4,$t4,$s0
    sw      $t2,MCP_BEAM_OPEN($s1)
    sw      $s0,MCP_EPOCH($s1)
    sw      $t0,MCP_START($s1)
    sw      $t1,MCP_START+4($s1)
    sw      $t3,MCP_RELEASE($s1)
    sw      $t4,MCP_RELEASE+4($s1)

    .macro wait_age age
1:  mfc0    $t0,$9
    subu    $t0,$t0,$s0
    sltu    $t1,$t0,\age
    bnez    $t1,1b
     nop
    .endm

    .macro sp_sample age, out
    li      $t4,\age
    wait_age $t4
    mfc0    $t0,$9
    lw      $t1,16($s4)
    lw      $t2,4($s4)
    lw      $t3,8($s4)
    mfc0    $t4,$9
    subu    $t0,$t0,$s0
    subu    $t4,$t4,$s0
    sw      $t0,\out($s1)
    sw      $t4,\out+4($s1)
    sw      $t1,\out+8($s1)
    sw      $t2,\out+12($s1)
    sw      $t3,\out+16($s1)
    .endm

    .macro dpc_sample base, offset
    mfc0    $t0,$9
    lw      $t1,4($s2)
    lw      $t2,8($s2)
    lw      $t3,12($s2)
    lw      $t4,8($s3)
    mfc0    $t5,$9
    subu    $t0,$t0,$s0
    subu    $t5,$t5,$s0
    sw      $t0,\offset(\base)
    sw      $t5,\offset+4(\base)
    sw      $t1,\offset+8(\base)
    sw      $t2,\offset+12(\base)
    sw      $t3,\offset+16(\base)
    sw      $t4,\offset+20(\base)
    .endm

    sp_sample 56,MCP_SP
    sp_sample 256,MCP_SP+20
    addiu   $a2,$s1,MCP_WRITES
    addiu   $a3,$s1,MCP_CUTS
    lw      $a1,MCP_FROM($s1)
    lw      $s5,MCP_MARKER_ADDR($s1)
    addiu   $a1,$a1,MCP_INITIAL_END
    or      $t8,$zero,$zero
.Loffer:
    andi    $t6,$t8,31
    xori    $t7,$t8,MCP_OFFERS-1
    andi    $t7,$t7,63
    bnez    $t7,1f
     nop
    lw      $a1,MCP_END($s1)
    or      $t6,$zero,$zero
1:  lw      $t9,0($a2)
    bnez    $t6,2f
     addiu  $t4,$t9,-RDP_FETCH_PRE_OFFER
    wait_age $t4
    dpc_sample $a3,0
2:  wait_age $t9
    mfc0    $t0,$9
    sw      $a1,4($s2)
    sync
    mfc0    $t1,$9
    subu    $t0,$t0,$s0
    subu    $t1,$t1,$s0
    sw      $t0,4($a2)
    sw      $t1,8($a2)
    bnez    $t6,3f
     nop
    dpc_sample $a3,24
    addiu   $a3,$a3,48
3:  beqz    $s5,.Lnext
     addiu  $t4,$t9,320
    /* One read per offer interval. Keep it clear of the next anchor. */
    mfc0    $t0,$9
    subu    $t0,$t0,$s0
    addiu   $t1,$t9,448
    sltu    $t1,$t0,$t1
    beqz    $t1,.Lnext
     nop
    wait_age $t4
    mfc0    $t0,$9
    lw      $t2,0($s5)
    mfc0    $t1,$9
    lw      $t3,MCP_CLEAR($s1)
    subu    $t0,$t0,$s0
    subu    $t1,$t1,$s0
    lw      $t4,MCP_MARKER+20($s1)
    addiu   $t4,$t4,1
    sw      $t4,MCP_MARKER+20($s1)
    bne     $t2,$t3,4f
     nop
    sw      $t0,MCP_MARKER($s1)
    b       .Lnext
     sw     $t1,MCP_MARKER+4($s1)
4:  sw      $t0,MCP_MARKER+8($s1)
    sw      $t1,MCP_MARKER+12($s1)
    sw      $t2,MCP_MARKER+16($s1)
    or      $s5,$zero,$zero
.Lnext:
    addiu   $t8,$t8,1
    addiu   $a1,$a1,MCP_END_STRIDE
    sltiu   $t0,$t8,MCP_OFFERS
    bnez    $t0,.Loffer
     addiu  $a2,$a2,12

    /* Poll the independent terminal CURRENT and MI.DP witnesses. Hold
       the last negative and first positive stamps in registers. */
    lw      $a2,MCP_END($s1)
    lw      $a0,MCP_WRITES+12*(MCP_OFFERS-1)+4($s1)
    or      $a1,$a0,$zero
    or      $a3,$zero,$zero
    or      $t8,$zero,$zero
    li      $t9,RDP_FETCH_END_LIMIT
.Lterminal:
    bnez    $a3,.Lirq
     nop
    mfc0    $t0,$9
    lw      $t1,8($s2)
    mfc0    $t2,$9
    subu    $t0,$t0,$s0
    subu    $t2,$t2,$s0
    bne     $t1,$a2,1f
     nop
    b       .Lirq
     or     $a3,$t2,$zero
1:  or      $a0,$t0,$zero
.Lirq:
    bnez    $t8,2f
     nop
    mfc0    $t0,$9
    lw      $t1,8($s3)
    mfc0    $t2,$9
    subu    $t0,$t0,$s0
    subu    $t2,$t2,$s0
    andi    $t1,$t1,0x20
    beqz    $t1,1f
     nop
    b       2f
     or     $t8,$t2,$zero
1:  or      $a1,$t0,$zero
2:  beqz    $t8,3f
     nop
    bnez    $a3,.Lsettled
     nop
3:  mfc0    $t0,$9
    subu    $t0,$t0,$s0
    sltu    $t0,$t0,$t9
    bnez    $t0,.Lterminal
     nop
.Lsettled:
    sw      $a0,MCP_CURRENT($s1)
    sw      $a3,MCP_CURRENT+4($s1)
    sw      $a1,MCP_IRQ($s1)
    sw      $t8,MCP_IRQ+4($s1)
    dpc_sample $s1,MCP_TERMINAL
    beqz    $t8,1f
     ori    $t0,$zero,0x800
    sw      $t0,0($s3)
    sync
1:  lw      $t0,8($s3)
    lui     $t1,0xa440
    lw      $t1,16($t1)
    sw      $t0,MCP_ACK($s1)
    sw      $t1,MCP_BEAM_CLOSE($s1)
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
.Lclock_end:
    .space MCP_CODE_BYTES-(.-accu_matched_placement_image)
    .size accu_matched_placement_image,.-accu_matched_placement_image
    .set pop
