/* All variants execute from the same warm I-cache lines. Only the
 * two adjacent Count-write slots and the restoration slot are patched. */
    .set noreorder
    .set noat
    .section .text.rdp_posted_phase,"ax",@progbits
    .balign 4096
code_start:

    .macro quiet_reference offset
    .balign 32
    mfc0    $8,$9
    nop
    nop
    nop
    nop
    mfc0    $9,$9
    nop
    lw      $10,64($s3)
    xor     $0,$0,$0
    mfc0    $11,$9
    mfc0    $12,$9
    sw      $8,\offset+0($s0)
    sw      $9,\offset+4($s0)
    sw      $11,\offset+8($s0)
    sw      $12,\offset+12($s0)
    sw      $10,\offset+16($s0)
    .endm

    .globl accu_rdp_posted_phase_measure
    .ent accu_rdp_posted_phase_measure
accu_rdp_posted_phase_measure:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    move    $s0,$a0
    lw      $a2,0($a1)
    lw      $s1,4($a1)
    lw      $s2,8($a1)
    lw      $a3,12($a1)
    lui     $s3,0xa052
    lui     $s4,0xa410
    lui     $s5,0x835c
    ori     $s5,$s5,0x26a9
    la      $25,.Lseven
    la      $8,code_start
    la      $9,code_end
1:  cache   0x14,0($8)
    addiu   $8,$8,32
    bne     $8,$9,1b
     nop
    sync
    lw      $8,64($s3)
    quiet_reference 0
    .rept 121
    nop
    .endr
    quiet_reference 20
    .rept 157
    nop
    .endr
    quiet_reference 40

    /* The pre-offer slide explores CPU phase outside all measured
     * intervals. Each reciprocal Count pair uses the same slide. */
    la      $8,.Lsubmit
    sll     $9,$s2,2
    subu    $8,$8,$9
    li      $12,360
    jr      $8
     nop
    .rept 5
    nop
    .endr
.Lsubmit:
    mfc0    $24,$9
    sw      $a2,0($s4)
    mfc0    $a2,$9
    mfc0    $8,$9
    mfc0    $9,$9
    sw      $s1,4($s4)
    sync
    mfc0    $10,$9
1:  addiu   $12,$12,-1
    bnez    $12,1b
     nop
    mfc0    $11,$9
    lw      $12,8($s4)
    xor     $12,$12,$0
    mfc0    $13,$9
    lw      $14,12($s4)
    xor     $14,$14,$0
    mfc0    $15,$9
    sw      $8,60($s0)
    sw      $9,64($s0)
    sw      $10,68($s0)
    sw      $11,72($s0)
    sw      $12,76($s0)
    sw      $13,80($s0)
    sw      $14,84($s0)
    sw      $15,88($s0)
    sw      $24,148($s0)
    sw      $a2,152($s0)

    .balign 32
    .globl accu_rdp_posted_phase_pre
accu_rdp_posted_phase_pre:
    mfc0    $s6,$9
    mfc0    $s7,$9
    .globl accu_rdp_posted_phase_seed
accu_rdp_posted_phase_seed:
    nop
    nop
    nop
    nop
    nop
    nop
    mfc0    $2,$9              /* Five slots before the opening MFC0. */
    nop
    nop
    nop
    jr      $25
    .globl accu_rdp_posted_phase_open
accu_rdp_posted_phase_open:
     mfc0   $3,$9

    .balign 32
    nop
.Lseven:
    .globl accu_rdp_posted_phase_body
accu_rdp_posted_phase_body:
    sw      $s5,4($s3)
    sw      $s5,8($s3)
    sw      $s5,12($s3)
    sw      $s5,16($s3)
    sw      $s5,20($s3)
    sw      $s5,24($s3)
    sw      $s5,28($s3)
    mfc0    $8,$9
    mfc0    $9,$9
    sync
    mfc0    $10,$9
    mfc0    $11,$9
    lw      $12,12($s4)
    xor     $12,$12,$0
    mfc0    $13,$9
    .globl accu_rdp_posted_phase_body_end
accu_rdp_posted_phase_body_end:
    .if (. - accu_rdp_posted_phase_body) != 15 * 4
    .error "Expected fixed posted-store body slots"
    .endif
    lw      $14,8($s4)
    xor     $14,$14,$0
    mfc0    $15,$9

    sw      $s6,92($s0)
    sw      $s7,96($s0)
    sw      $2,100($s0)
    sw      $3,104($s0)
    sw      $8,108($s0)
    sw      $9,112($s0)
    sw      $10,116($s0)
    sw      $11,120($s0)
    sw      $12,124($s0)
    sw      $13,128($s0)
    sw      $14,132($s0)
    sw      $15,136($s0)
    /* Bring the running Count label back close to its original value.
     * Fresh quiet anchors calibrate each visit's CPU/RCP phase. */
    mfc0    $8,$9
    addu    $8,$8,$a3
    .globl accu_rdp_posted_phase_restore
accu_rdp_posted_phase_restore:
    nop
    nop
    nop
    mfc0    $9,$9
    sw      $8,140($s0)
    sw      $9,144($s0)

    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $31
     addiu  $sp,$sp,64
    .end accu_rdp_posted_phase_measure
    .balign 32
code_end:
    .org code_start+4096


/* Copy one template into the same warmed slots before each visit. The
 * first store and all pre-offer/Count instructions stay at fixed PCs.
 * Observe only in dedicated visits, after the issue taps and before SYNC. */
    .section .rodata.rdp_posted_prefix,"a",@progbits
    .balign 4
    .globl accu_rdp_posted_prefix_templates
accu_rdp_posted_prefix_templates:
    .macro prefix words, read=-1
    .set dest,4
    .rept \words
    sw      $s5,dest($s3)
    .set dest,dest+4
    .endr
    mfc0    $8,$9
    mfc0    $9,$9
    .if \read < 0
    sync
    mfc0    $10,$9
    mfc0    $11,$9
    .rept 7-\words
    nop
    .endr
    lw      $12,12($s4)
    xor     $12,$12,$0
    mfc0    $13,$9
    .else
    lw      $12,\read($s3)
    xor     $12,$12,$0
    mfc0    $10,$9             /* First Count after the observed read. */
    sync
    mfc0    $11,$9             /* Paired post-SYNC Count reads. */
    mfc0    $13,$9
    .space  (7-\words)*4      /* Keep $12 and $13 across the old STATUS slots. */
    .endif
    .endm

    prefix 1
    prefix 2
    prefix 4
    prefix 7
    prefix 4,16
    prefix 4,64
    .if (. - accu_rdp_posted_prefix_templates) != 6 * 15 * 4
    .error "Posted prefix templates must fit the original body slots"
    .endif
