#include "si_settled_store_layout.h"
#include "si_posted_read.h"
#include "si_pif_write_crossover_layout.h"
#include "si_serial_phase.inc"
#include "si_completion_edge.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.461.si_settled_store,"a",@progbits
    .balign 32
    .globl pst_image,pst_upload,pst_store,pst_poll,pst_read,pst_end

/* a0 = warmed trace, a1 = first gate in CPU clocks from the
   guard, a2 = treatment, a3 = direction. */
pst_image:
    addiu   $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    sd      $fp,72($sp)
    move    $fp,$a1
    move    $s7,$a2
    lui     $s0,0xa480
    lui     $s1,0xa430
    li      $s2,0xbfc007c0

    li      $t0,PST_CODE
    addiu   $t1,$t0,pst_end-pst_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    move    $t0,$a0
    addiu   $t1,$a0,PST_TRACE_BYTES
1:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,1b
     nop
    mfc0    $t2,$9
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    sltiu   $t0,$t0,PWC_REST
    bnez    $t0,1b
     nop

    /* Take a BANK bracket before acquisition. There are no more
       RI reads inside the copied worker. */
    lui     $t9,0xa470
    mfc0    $t5,$9
    move    $t4,$t5
    lw      $t6,16($t9)
.Lbank:
    mfc0    $t0,$9
    lw      $t1,16($t9)
    mfc0    $t2,$9
    xor     $t3,$t6,$t1
    srl     $t3,$t3,16
    andi    $t3,$t3,1
    beqz    $t3,.Lbank_next
     srl    $t3,$t1,16
    andi    $t3,$t3,1
    bne     $t3,$a3,.Lbank_found
     nop
.Lbank_next:
    move    $t6,$t1
    move    $t4,$t0
    .rept 32
    nop
    .endr
    subu    $t2,$t2,$t5
    sltiu   $t2,$t2,16384
    bnez    $t2,.Lbank
     nop
    b       .Linvalid
     li     $v0,PST_ACQUISITION
.Lbank_found:
    si_save_count PST_BANK,$t4,$t2,$t1
    subu    $s6,$t2,$t4
    srl     $s6,$s6,1
    addu    $s6,$s6,$t4
    /* Check the following edge independently of the offer selection.
       Both brackets remain available in the receipt. */
    move    $t4,$t2
    move    $t5,$t2
    move    $t6,$t1
.Lbank_next_edge:
    mfc0    $t0,$9
    lw      $t1,16($t9)
    mfc0    $t2,$9
    xor     $t3,$t6,$t1
    srl     $t3,$t3,16
    andi    $t3,$t3,1
    bnez    $t3,.Lbank_pair
     nop
    move    $t4,$t0
    .rept 29
    nop
    .endr
    subu    $t0,$t2,$t5
    sltiu   $t0,$t0,8192
    bnez    $t0,.Lbank_next_edge
     nop
    b       .Linvalid
     li     $v0,PST_ACQUISITION
.Lbank_pair:
    si_save_count PST_BANK_NEXT,$t4,$t2,$t1
    li      $t9,SI_POSTED_GUARD
    move    $t6,$zero
    move    $t7,$zero
    lw      $t8,8($s2)
    or      $t8,$t8,$zero
    mfc0    $s3,$9
    bne     $t8,$t9,.Linvalid
     li     $v0,1
    sw      $s3,PST_START($a0)

    /* PXS1 interval encoding. The guarded dependent-use stamp
       supplies both the local history and the Count phase. */
.Lhistory:
    move    $t3,$s3
    lw      $t8,8($s2)
    or      $t8,$t8,$zero
    si_count_taps $s3,$s4,$s5
    bne     $t8,$t9,.Linvalid
     li     $v0,1
    subu    $t0,$s3,$t3
    addiu   $t6,$t6,1
    addiu   $t0,$t0,-(31*PUC_EPOCH-2)
    sltiu   $t1,$t0,5
    bnez    $t1,.Lmatch
     sll    $t7,$t7,1
    addiu   $t0,$t0,-PUC_EPOCH
    sltiu   $t1,$t0,5
    bnez    $t1,.Lblocked
     nop
    addiu   $t0,$t0,-PUC_EPOCH
    sltiu   $t1,$t0,5
    beqz    $t1,.Loff_grid
     nop
    sll     $t7,$t7,1
    ori     $t7,$t7,1
.Lblocked:
    sll     $t7,$t7,1
    ori     $t7,$t7,1
.Lmatch:
    sltiu   $t0,$t6,PXS_LIMIT
    beqz    $t0,.Llost
     sltiu  $t1,$t6,28
    bnez    $t1,.Lhistory
     sll    $t0,$t7,4
    srl     $t0,$t0,4
    addiu   $t1,$a0,PST_SIGNATURES
    move    $t2,$zero
1:  lw      $t4,0($t1)
    lw      $t5,4($t1)
    beq     $t0,$t4,.Lcandidate
     nop
    beq     $t0,$t5,.Lcandidate
     nop
    addiu   $t2,$t2,1
    sltiu   $t4,$t2,4
    bnez    $t4,1b
     addiu  $t1,$t1,8
    b       .Lhistory
     nop
.Lcandidate:
    /* A later guard is one PIF word farther along. Remove one
       serial period from the gate to keep the same offer position. */
    addiu   $a3,$t2,75
    /* The guard consumes its own word. Lane zero cannot offer at
       position 78 after using that position as its last guard. */
    lw      $t1,PST_OFFER_POSITION($a0)
    sltu    $t1,$a3,$t1
    beqz    $t1,.Lhistory
     nop
    li      $t0,1
    subu    $t0,$t0,$t2
    sll     $t1,$t0,1
    addu    $t0,$t0,$t1
    sll     $t0,$t0,5
    addu    $a2,$fp,$t0
    lw      $t2,PST_CANDIDATES($a0)
    addiu   $t2,$t2,1
    sw      $t2,PST_CANDIDATES($a0)
    /* The cached direct-only control does no timed RDRAM work.
       DMA and the chained SW use independently projected BANK. */
    beqz    $s7,.Lselected
     srl    $t0,$a2,1
    addu    $t0,$t0,$s3
    subu    $t0,$t0,$s6
    sll     $t1,$t0,4
    li      $t2,PST_BANK_PERIOD
    divu    $zero,$t1,$t2
    mfhi    $t1
    sltiu   $t2,$t1,PST_BANK_MIN_UPLOAD*PST_BANK_SCALE
    bnez    $t2,.Lhistory
     nop
    li      $t2,PST_BANK_MAX_UPLOAD*PST_BANK_SCALE
    sltu    $t2,$t1,$t2
    beqz    $t2,.Lhistory
     sltiu  $t2,$s7,PST_CHAIN_0
    bnez    $t2,.Lselected
     nop
    sltiu   $t1,$s7,PST_CHAIN_TARGET
    beqz    $t1,1f
     nop
    b       2f
     addiu  $t0,$t0,PST_CHAIN_ESTIMATE
1:  addiu   $t1,$s7,PST_TARGET_POS-PST_CHAIN_TARGET+PST_UPLOAD_WORDS+PST_DIRECT_LEAD
    subu    $t1,$t1,$a3
    sll     $t0,$t1,1
    addu    $t0,$t0,$t1
    sll     $t0,$t0,4
    addu    $t0,$t0,$s3
    subu    $t0,$t0,$s6
2:
    sll     $t1,$t0,4
    li      $t2,PST_BANK_PERIOD
    divu    $zero,$t1,$t2
    mfhi    $t1
    sltiu   $t2,$t1,PST_BANK_MIN*PST_BANK_SCALE
    bnez    $t2,.Lhistory
     nop
    sltiu   $t2,$t1,PST_BANK_MAX_STORE*PST_BANK_SCALE
    beqz    $t2,.Lhistory
     nop
.Lselected:
    si_save_count PST_REF,$s3,$s4,$s5
    sw      $t8,PST_GUARD($a0)
    sw      $t6,PST_STEPS($a0)
    sw      $t7,PST_HISTORY($a0)
    sw      $t3,PST_PREVIOUS($a0)
    sw      $a3,PST_MATCHED($a0)
    subu    $s4,$s4,$s3
    addiu   $s4,$s4,-1
    addu    $t0,$a2,$s4
    srl     $v0,$t0,1
    addu    $v0,$v0,$s3
    andi    $v1,$t0,1
    li      $s5,SI_POSTED_TAG
    li      $s6,0x1fc007c0
    beqz    $s7,.Ldirect_gate
     nop
    move    $fp,$a3
    bal     .Lgate
     nop
    si_count_taps $t3,$t4,$t5
pst_upload:
    sw      $s6,16($s0)
    si_save_count PST_UPLOAD,$t3,$t4,$t5
    move    $a1,$t3
    bal     .Ledges
     addiu  $a2,$a0,PST_UPLOAD_EDGES
    li      $t0,PST_WR_ONLY
    beq     $s7,$t0,.Lrecover
     nop

    mfc0    $t0,$9
    sw      $zero,24($s0)
    sync
    lw      $t1,24($s0)
    lw      $t2,8($s1)
    mfc0    $t3,$9
    sw      $t0,PST_ACK($a0)
    sw      $t3,PST_ACK+4($a0)
    sw      $t1,PST_ACK+8($a0)
    sw      $t2,PST_ACK+12($a0)
    andi    $t1,$t1,0x1003
    andi    $t2,$t2,2
    or      $t1,$t1,$t2
    bnez    $t1,.Lreturn
     li     $v0,PST_TERMINAL

    /* Extra controls cross the single blocked word in the main
       loop's first call, keeping the original upload visit. */
    sltiu   $t0,$s7,PST_CHAIN_TARGET
    bnez    $t0,.Lcompact_dwell
     nop
    addiu   $t1,$s7,PST_TARGET_POS-PST_CHAIN_TARGET+PST_UPLOAD_WORDS+PST_DIRECT_LEAD
    subu    $t1,$t1,$fp
    sll     $v0,$t1,1
    addu    $v0,$v0,$t1
    sll     $v0,$v0,4
    addu    $v0,$v0,$s3
    b       .Ldirect_gate
     move   $v1,$s4

    /* PUC1's first reachable post-ACK phase and whole-word dwell.
       A direct SW follows without another history read. */
.Lcompact_dwell:
    mfc0    $t0,$9
    subu    $t0,$t0,$s3
    li      $t1,PUC_EPOCH
    divu    $zero,$t0,$t1
    mfhi    $t1
    subu    $t0,$t0,$t1
    addu    $v0,$s3,$t0
    li      $t1,PST_CHAIN_0
    beq     $s7,$t1,1f
     nop
    addiu   $v0,$v0,PUC_EPOCH/2
1:  mfc0    $t1,$9
    addiu   $t1,$t1,24
2:  subu    $t2,$v0,$t1
    bgez    $t2,3f
     nop
    b       2b
     addiu  $v0,$v0,PUC_EPOCH
3:  addiu   $v0,$v0,PUC_SETTLED
    move    $v1,$s4
.Ldirect_gate:
    bal     .Lgate
     nop
    si_count_taps $t3,$t4,$t5
    nop                           /* PUC1's eighth clock is the SW. */
pst_store:
    sw      $s5,4($s2)
    si_count_taps $t6,$t7,$t8
    si_save_count PST_STORE,$t3,$t4,$t5
    si_save_count PST_STORE_END,$t6,$t7,$t8
    move    $a1,$t3
    bal     .Ledges
     addiu  $a2,$a0,PST_STORE_EDGES

    /* Four dependent guard closes before the final ACK. There are
       no PIF, RI or other side reads in the terminal loop. */
.Lrecover:
    addiu   $t8,$a0,PST_RECOVERY
    li      $t7,PST_RECOVERY_COUNT
pst_read:
    lw      $t6,8($s2)
    or      $t6,$t6,$zero
    si_count_taps $t3,$t4,$t5
    sw      $t3,0($t8)
    sw      $t4,4($t8)
    sw      $t5,8($t8)
    sw      $t6,12($t8)
    addiu   $t7,$t7,-1
    bnez    $t7,pst_read
     addiu  $t8,$t8,16
    b       .Lreturn
     move   $v0,$zero

.Loff_grid:
    sw      $t3,PST_PREVIOUS($a0)
    si_save_count PST_REF,$s3,$s4,$s5
    li      $v0,PST_OFF_GRID
    b       .Linvalid
     nop
.Llost:
    li      $v0,PST_ACQUISITION
.Linvalid:
    sw      $t6,PST_STEPS($a0)
    b       .Lreturn
     sw     $t7,PST_HISTORY($a0)
.Ledges:
    si_completion_edges .Lterminal_fail,8192,pst_poll
.Lterminal_fail:
    b       .Lreturn
     li     $v0,PST_TERMINAL
.Lgate:
    si_gate_count .Lgate_fail
.Lgate_fail:
    li      $v0,PST_GATE
.Lreturn:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    ld      $fp,72($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32
pst_end:
    .set pop
