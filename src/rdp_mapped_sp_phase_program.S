    .set noreorder
    .text
    .balign 32
    .ent accu_mapped_sp_schedule
    .globl accu_mapped_sp_schedule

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

accu_mapped_sp_schedule:
    addiu   $sp,$sp,-64
    sd      $16,0($sp)
    sd      $17,8($sp)
    sd      $18,16($sp)
    sd      $19,24($sp)
    sd      $20,32($sp)
    sd      $21,40($sp)
    sd      $22,48($sp)
    sd      $23,56($sp)
    la      $2,.Ltimed
    la      $3,.Ltimed_end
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
.Ltimed:
    event $8,$9,$10,$17,$18,$19
    event $11,$12,$13,$20,$21,$22
    event $14,$15,$16,$23,$24,$25
    .balign 32
.Ltimed_end:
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
    .end accu_mapped_sp_schedule
