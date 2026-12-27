    .balign 8
    .globl accu_first_rsp, accu_first_rsp_end, accu_first_rsp_offer
    .globl accu_first_rsp_before, accu_first_rsp_read, accu_first_rsp_after, accu_first_rsp_marker, accu_first_rsp_drain
accu_first_rsp:
    lw      $1,PGO_SP_SOURCE($zero)
    lw      $2,PGO_SP_LEN($zero)
    lw      $3,PGO_SP_TAP_DELAY($zero) /* Byte offset to the selected NOP entry. */
    lw      $4,PGO_SP_DEST($zero)
    ori     $5,$zero,0x0400
    ori     $6,$zero,0x1000
    ori     $7,$zero,0x4000
    ori     $12,$zero,0x10
    or      $13,$zero,$zero
    or      $14,$zero,$zero
    .rept PGO_RSP_WAIT
    nop
    .endr
    mtc0    $4,$0
    mtc0    $1,$1
    mtc0    $5,$4
accu_first_rsp_offer:
    mtc0    $2,$2
    mtc0    $6,$4
    mfc0    $9,$4
    jr      $3
     nop
    .rept PGO_FIRST_LOCAL_SLOTS
    nop
    .endr
accu_first_rsp_before:
    nop
    nop
accu_first_rsp_read:
    or      $8,$zero,$zero
accu_first_rsp_after:
    nop
    nop
    mtc0    $7,$4
accu_first_rsp_marker:
    nop                              /* Optional IP2 marker after the read. */
    .rept 352
    nop
    .endr
accu_first_rsp_drain:
    ori     $10,$zero,4096
12:
    mfc0    $11,$6
    beqz    $11,13f
     addiu  $10,$10,-1
    bnez    $10,12b
     nop
13:
    sw      $8,PGO_SP_RESULT($zero)
    sw      $9,PGO_SP_QUEUE($zero)
    sw      $13,PGO_SP_PEER($zero)
    sw      $14,PGO_SP_PEER_END($zero)
    break   0
accu_first_rsp_end:
