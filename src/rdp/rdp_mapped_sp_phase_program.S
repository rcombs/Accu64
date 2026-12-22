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

/* Only the data-selected offer slot differs. Both paths take a JR and a
 * direct jump, with the same marker PCs and instruction counts. */
    .set noreorder
    .set noat
    .section .rodata.mapped_sp_release,"a",@progbits
    .balign 4
    .globl accu_mapped_release_rsp
    .globl accu_mapped_release_rsp_end
    .globl accu_mapped_release_rsp_dma
    .globl accu_mapped_release_rsp_dry
accu_mapped_release_rsp:
    lw      $1,RSP_STARTUP_INPUT($0)
    lw      $4,RSP_STARTUP_INPUT + 4($0)
    lw      $2,RSP_STARTUP_INPUT + 8($0)
    lw      $5,RSP_STARTUP_INPUT + 12($0)
    lw      $6,RSP_STARTUP_INPUT + 16($0)
    lw      $7,RSP_STARTUP_INPUT + 20($0)
    ori     $3,$0,RSP_STARTUP_DATA
    mtc0    $3,$0
    mtc0    $1,$1
    jr      $7
     mtc0   $2,$4                   /* SIG0, before the offer slot */
accu_mapped_release_rsp_dma:
    .word   0x08000000 | ((RSP_STARTUP_IMEM + .Lrelease_rsp_post - accu_mapped_release_rsp) / 4)
     mtc0   $4,$2
accu_mapped_release_rsp_dry:
    .word   0x08000000 | ((RSP_STARTUP_IMEM + .Lrelease_rsp_post - accu_mapped_release_rsp) / 4)
     nop
.Lrelease_rsp_post:
    mtc0    $5,$4                   /* SIG1, after the offer slot */
    ori     $7,$0,17
1:  addiu   $7,$7,-1
    bnez    $7,1b
     nop
    mtc0    $6,$4                   /* SIG2 at a fixed later slot */
2:  mfc0    $5,$6
    bnez    $5,2b
     nop
    sw      $0,RSP_STARTUP_SUM($0)
    break   0
accu_mapped_release_rsp_end:

    .section .text.accu64.after_timing.mapped_sp_release,"ax"
    .balign 32
    .globl accu_mapped_release_schedule
    .ent accu_mapped_release_schedule
accu_mapped_release_schedule:
    addiu   $sp,$sp,-64
    sd      $16,0($sp)
    sd      $17,8($sp)
    sd      $18,16($sp)
    sd      $19,24($sp)
    sd      $20,32($sp)
    sd      $21,40($sp)
    sd      $22,48($sp)
    sd      $23,56($sp)
    la      $2,.Lrelease_timed
    la      $3,.Lrelease_timed_end
1:  cache   0x14,0($2)
    addiu   $2,$2,32
    bne     $2,$3,1b
     nop
    sync
    lw      $8,0($a0)               /* Absolute END deadline */
    lw      $9,4($a0)               /* END value */
    lw      $10,8($a0)              /* Earliest launch calculation */
    lw      $11,12($a0)             /* Desired launch CPU phase */
    lw      $12,16($a0)             /* BUSY poll, or Cause */
    lui     $13,0xa410
    lui     $14,0xa404
    ori     $15,$0,1                /* clear HALT */

    /* Calculate from the first upcoming occurrence of the requested phase.
     * Opening the gate 16 Count before the desired sample allows the
     * calculation to finish within the preceding 32 CPU-clock window. */
    .macro phase_wait deadline,phase
    addiu   $24,\deadline,-16
    la      $25,.Lphase_sample\@
    wait_count $24
    mfc0    $24,$9
    mfc0    $26,$9
    sll     $27,$24,1
    subu    $26,$26,$24
    addu    $27,$27,$26
    addiu   $27,$27,12
    subu    $27,\phase,$27
    andi    $27,$27,31
    sll     $27,$27,2
    subu    $25,$25,$27
    jr      $25
     nop
    .rept 31
    nop
    .endr
.Lphase_sample\@:
    .endm
    .balign 32
.Lrelease_timed:
    phase_wait $8,$0
    mfc0    $16,$9
    mfc0    $7,$9
    sw      $9,4($13)
    sync
    mfc0    $17,$9

    phase_wait $10,$11
    mfc0    $18,$9
    mfc0    $19,$9
    sw      $15,16($14)
    sync
    mfc0    $20,$9

    addiu   $24,$18,192
    move    $8,$18
    move    $9,$18
    move    $10,$0
    move    $11,$0
    beqz    $12,.Lrelease_cause
     nop

    /* The status read is the only device access in the BUSY observer. */
.Lrelease_busy:
    mfc0    $21,$9
    lw      $23,16($14)
    or      $23,$23,$0
    mfc0    $22,$9
    andi    $2,$23,4
    bnez    $2,.Lrelease_save
     addiu  $11,$11,1
    subu    $3,$22,$24
    bgez    $3,.Lrelease_save
     nop
    move    $8,$21
    move    $9,$22
    b       .Lrelease_busy
     move   $10,$23

    /* Poll Cause every five CPU slots in the unrolled section. Each
     * Count read follows its Cause read in the next instruction slot.
     * Two register pairs preserve the last negative and first positive. */
    .macro release_cause value,stamp,found
    mfc0    \value,$13
    mfc0    \stamp,$9
    andi    $2,\value,0x400
    bnez    $2,\found
     addiu  $11,$11,1
    .endm

.Lrelease_cause:
    .rept 4
    release_cause $23,$22,.Lrelease_first
    release_cause $10,$9,.Lrelease_second
    .endr
    subu    $3,$9,$24
    bltz    $3,.Lrelease_cause
     nop
.Lrelease_second:
    move    $8,$22
    move    $2,$23
    move    $22,$9
    move    $23,$10
    move    $9,$8
    move    $10,$2
.Lrelease_first:
    addiu   $21,$22,-1
    addiu   $8,$9,-1
    /* One poll means the initial Cause read before release is the
     * lower witness. Keep the saved launch boundary in that case. */
    addiu   $2,$11,-1
    bnez    $2,.Lrelease_save
     nop
    move    $8,$18

.Lrelease_save:
    lui     $12,0xa440
    mfc0    $13,$9
    lw      $14,16($12)
    or      $14,$14,$0
    mfc0    $15,$9
    sw      $16,0($a1)
    sw      $17,4($a1)
    sw      $18,8($a1)
    sw      $19,12($a1)
    sw      $20,16($a1)
    sw      $8,20($a1)
    sw      $9,24($a1)
    sw      $10,28($a1)
    sw      $21,32($a1)
    sw      $22,36($a1)
    sw      $23,40($a1)
    sw      $11,44($a1)
    sw      $13,48($a1)
    sw      $15,52($a1)
    sw      $14,56($a1)
    sw      $7,60($a1)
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
    .balign 32
.Lrelease_timed_end:
    .end accu_mapped_release_schedule
