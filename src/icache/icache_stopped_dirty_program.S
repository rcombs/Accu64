#include "icache_stopped_dirty_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.icache_stopped_dirty,"a",@progbits
    .balign 32
    .globl sdo_image,sdo_end,sdo_body,sdo_body_end,sdo_store

    .macro tag operation,reg,slot
    cache   \operation,0(\reg)
    nop
    nop
    nop
    mfc0    $t0,$28
    sw      $t0,\slot($s5)
    .endm

    .macro sdo_runner start,end,phased=0
\start:
    addiu   $sp,$sp,-88
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,64($sp)
    sw      $t1,68($sp)
    move    $s5,$a0
    lw      $s1,SDO_PLAN_VICTIM($a1)
    lw      $t2,SDO_PLAN_STATE($a1)
    lw      $t3,SDO_PLAN_FOLLOWER($a1)
    lw      $s7,SDO_PLAN_PRIME($a1)
    lw      $s6,SDO_PLAN_WITNESS($a1)
    lw      $a2,SDO_PLAN_LEAD($a1)
    lw      $a3,SDO_PLAN_PHASE($a1)
    .if \phased
    lw      $s4,SDO_PLAN_INCOMING($a1)
    lw      $v0,SDO_PLAN_ORIGIN($a1)
    .else
    li      $s4,SDO_INCOMING
    .endif
    li      $s3,SDO_STORE
    li      $s2,SDO_BODY
    li      $s0,SDO_CODE
    addiu   $s0,$s0,.Lreturned\@-\start

    cache   0x01,0($s4)
    beqz    $t2,1f
     nop
    lw      $t4,0($s1)
    li      $t4,SDO_DIRTY
    b       2f
     sw     $t4,0($s1)
1:  lw      $t4,0($s4)
2:  sync
    tag     0x05,$s4,SDO_DATA_PRE

    li      $t4,SDO_CODE
    addiu   $t5,$t4,\end-\start
3:  cache   0x14,0($t4)
    addiu   $t4,$t4,32
    bne     $t4,$t5,3b
     nop
    move    $t4,$s2
    addiu   $t5,$t4,SDO_BODY_BYTES
4:  cache   0x14,0($t4)
    addiu   $t4,$t4,32
    bne     $t4,$t5,4b
     nop
    addiu   $t5,$s2,SDO_COLD_OFF
    beqz    $t3,5f
     nop
    cache   0x10,0($t5)
5:  tag     0x04,$t5,SDO_CODE_PRE

    /* The only MMIO on the launch path is the BANK edge bracket.
       Reopen the three fixture pages after it, before the Count gate. */
    lui     $t8,0xa470
    lui     $t6,1
    mfc0    $v1,$9
    lw      $t1,16($t8)
    move    $a0,$v1
6:  mfc0    $t4,$9
    lw      $t3,16($t8)
    mfc0    $t2,$9
    xor     $t5,$t1,$t3
    and     $t5,$t5,$t3
    and     $t5,$t5,$t6
    bnez    $t5,7f
     subu   $t5,$t2,$v1
    move    $a0,$t4
    sltiu   $t5,$t5,20000
    bnez    $t5,6b
     move   $t1,$t3
    move    $t3,$zero
7:  addu    $a2,$t2,$a2
    sw      $a0,SDO_EDGE($s5)
    sw      $t2,SDO_EDGE+4($s5)
    sw      $t1,SDO_RI($s5)
    sw      $t3,SDO_RI+4($s5)
    sw      $a2,SDO_GATE($s5)
    li      $t0,SDO_REMOTE_PRIME|0x20000000
    .if \phased
    lui     $t1,0x2000
    or      $t1,$s4,$t1
    addiu   $t1,$t1,-0x80
    .else
    li      $t1,SDO_DATA_PRIME|0x20000000
    .endif
    lw      $t2,0($t0)
    lw      $t3,0($t1)
    lw      $t4,0($s7)
    /* Delay recording the returned primer words until after the
       timed path, to preserve the primed banks. */
    move    $s7,$t2
    move    $k0,$t3
    move    $k1,$t4
8:  mfc0    $t6,$9
    subu    $t6,$t6,$a2
    bltz    $t6,8b
     nop
    li      $t9,SDO_CODE
    addiu   $t9,$t9,.Lpad\@-\start+20
    .if \phased
    accu_count_phase_jump $v0
    .else
    accu_count_phase_jump
    .endif
.Lpad\@:
    .rept 5
    nop
    .endr
    b       .Lopen\@
     nop
    .balign 32
.Lopen\@:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    jr      $s2
     nop

.Lreturned\@:
    sw      $t0,SDO_STAMPS($s5)
    sw      $t1,SDO_STAMPS+4($s5)
    sw      $t2,SDO_STAMPS+8($s5)
    sw      $t3,SDO_STAMPS+12($s5)
    sw      $t4,SDO_STAMPS+16($s5)
    sw      $t5,SDO_STAMPS+20($s5)
    sw      $a2,SDO_HEAD($s5)
    sw      $a3,SDO_NEAR($s5)
    sw      $t7,SDO_USE_CLOSE($s5)
    sw      $t9,SDO_ROW_CLOSE($s5)
    sw      $a0,SDO_ALLOC_CLOSE($s5)
    sw      $t6,SDO_VALUE($s5)
    sw      $t8,SDO_ROW_VALUE($s5)
    sw      $v1,SDO_ALLOC_VALUE($s5)
    sw      $v0,SDO_MARKER($s5)
    sw      $s7,SDO_PRIME($s5)
    sw      $k0,SDO_PRIME+4($s5)
    sw      $k1,SDO_PRIME+8($s5)
    addiu   $t5,$s2,SDO_COLD_OFF
    tag     0x04,$t5,SDO_CODE_POST
    tag     0x05,$s4,SDO_DATA_POST
    lw      $t0,64($sp)
    lw      $t1,68($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     addiu  $sp,$sp,88
    .balign 32
\end:
    .endm

    sdo_runner sdo_image,sdo_end

    .balign 32
sdo_body:
    mfc0    $a2,$9
    .org sdo_body + SDO_NEAR_OFF
    mfc0    $a3,$9
    .org sdo_body + SDO_COLD_OFF
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    ori     $v0,$zero,SDO_MARK
    lw      $t6,0($s4)
    xor     $t6,$t6,$zero
    mfc0    $t7,$9
    lw      $t8,0($s6)
    xor     $t8,$t8,$zero
    mfc0    $t9,$9
    lw      $v1,0($s1)
    xor     $v1,$v1,$zero
    mfc0    $a0,$9
    jr      $s0
     nop
    .org sdo_body + SDO_BODY_BYTES
sdo_body_end:
sdo_store:
    sw      $s3,0($s4)
    .section .rodata.accu64.after_scopes.final.192.sdo_phase,"a",@progbits
    .balign 32
    .globl sdo_phase_image,sdo_phase_end
    sdo_runner sdo_phase_image,sdo_phase_end,1
    .set pop
