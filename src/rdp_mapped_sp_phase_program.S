#include "rdp_startup.h"

    .set noreorder
    .text
    .balign 32

/* Each event is absolute Count, address, value (zero means read).
 * All three events fit in registers. Read the beam before writing the report. */
    .macro wait_count deadline
1:  mfc0    $2,$9
    subu    $3,$2,\deadline
    bltz    $3,1b
     nop
    .endm

    .macro event deadline,address,data,lo,hi,value
    beqz    \data,2f
     nop
    wait_count \deadline
    mfc0    \lo,$9
    sw      \data,0(\address)
    sync
    mfc0    \hi,$9
    b       3f
     move   \value,\data
2:  wait_count \deadline
    mfc0    \lo,$9
    lw      \value,0(\address)
    or      \value,\value,$0
    mfc0    \hi,$9
3:
    .endm

/* Only the parcel profile polls Cause. Both release and END still use
 * the original warmed event instructions. The cause loop performs no
 * RDRAM or SP register access. */
    .macro marker deadline,lo,hi,value
    move    \lo,$20
1:  mfc0    $11,$9
    mfc0    \value,$13
    andi    $2,\value,0x400
    bnez    $2,2f
     mfc0   \hi,$9
    addiu   $3,\deadline,-32
    subu    $3,\hi,$3
    bltz    $3,1b
     move   \lo,$11
2:
    .endm

    .macro schedule name,parcels
    .balign 32
    .ent \name
    .globl \name
\name:
    addiu   $sp,$sp,-64
    sd      $16,0($sp)
    sd      $17,8($sp)
    sd      $18,16($sp)
    sd      $19,24($sp)
    sd      $20,32($sp)
    sd      $21,40($sp)
    sd      $22,48($sp)
    sd      $23,56($sp)
    la      $2,.Ltimed\@
    la      $3,.Ltimed_end\@
1:  cache   0x14,0($2)
    addiu   $2,$2,32
    bne     $2,$3,1b
     nop
    lw      $8,0($a0)
    lw      $9,4($a0)
    lw      $10,8($a0)
    lw      $11,12($a0)
    lw      $12,16($a0)
    lw      $13,20($a0)
    lw      $14,24($a0)
    lw      $15,28($a0)
    lw      $16,32($a0)
    .balign 32
.Ltimed\@:
    event $8,$9,$10,$17,$18,$19
    event $11,$12,$13,$20,$21,$22
    .if \parcels
    marker $14,$23,$24,$25
    .else
    event $14,$15,$16,$23,$24,$25
    .endif
    .balign 32
.Ltimed_end\@:
    lui     $8,0xa440
    mfc0    $9,$9
    lw      $11,16($8)
    or      $11,$11,$0
    mfc0    $10,$9
    sw      $17,0($a1)
    sw      $18,4($a1)
    sw      $19,8($a1)
    sw      $20,12($a1)
    sw      $21,16($a1)
    sw      $22,20($a1)
    sw      $23,24($a1)
    sw      $24,28($a1)
    sw      $25,32($a1)
    sw      $9,36($a1)
    sw      $10,40($a1)
    sw      $11,44($a1)
    ld      $16,0($sp)
    ld      $17,8($sp)
    ld      $18,16($sp)
    ld      $19,24($sp)
    ld      $20,32($sp)
    ld      $21,40($sp)
    ld      $22,48($sp)
    ld      $23,56($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .end \name
    .endm

    schedule accu_mapped_sp_schedule,0
    .section .text.accu64.after_timing.mapped_sp_marker,"ax"
    schedule accu_mapped_sp_marker,1

    .section .rodata
    .balign 4
    .globl accu_mapped_sp_local_slot
    .globl accu_mapped_sp_local_end
accu_mapped_sp_local_slot:
    lw      $6,RSP_STARTUP_DATA + 128 - 4($0)                /* Patched to the selected tail or the register sham. */
    or      $6,$6,$0
    ori     $5,$0,0x10
    mtc0    $5,$4                      /* Set raw MI.SP before draining or writing the ledger. */
1:  mfc0    $5,$6
    bne     $5,$0,1b
     nop
    sw      $6,RSP_VISIBILITY_OUTPUT($0)
    sw      $0,RSP_STARTUP_SUM($0)
    break   0
accu_mapped_sp_local_end:
