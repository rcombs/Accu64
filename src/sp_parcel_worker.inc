/* To instantiate this image, define the six PARCEL_RSP_* symbols. */
    .balign 16
    .globl PARCEL_RSP_START, PARCEL_RSP_END, PARCEL_RSP_OFFER, PARCEL_RSP_BREAK
PARCEL_RSP_START:
    sw      $1,PCR_RSP_SAVED+0($zero)
    sw      $2,PCR_RSP_SAVED+4($zero)
    sw      $3,PCR_RSP_SAVED+8($zero)
    sw      $4,PCR_RSP_SAVED+12($zero)
    lw      $1,PCR_RSP_SAVED+16($zero)
    ori     $2,$zero,PCR_LOCAL
    .globl PARCEL_RSP_LENGTH
PARCEL_RSP_LENGTH:
    ori     $3,$zero,PCR_LENGTH-1
    move    $4,$zero
    .rept 41
    nop
    .endr
    .globl PARCEL_RSP_PRE_MARKER
PARCEL_RSP_PRE_MARKER:
    nop                         /* Marker and operand only in separate witness visits. */
    nop
    nop
    mtc0    $2,$0
    mtc0    $1,$1
PARCEL_RSP_OFFER:
    mtc0    $3,$2
4:  mfc0    $1,$6
    beqz    $1,5f
     nop
    b       4b
     addiu  $4,$4,1
5:  sw      $4,PCR_RSP_POLL_COUNT($zero)
    .rept PCR_RSP_TAIL
    nop
    .endr
#ifdef PARCEL_RSP_RESTORE
    .globl PARCEL_RSP_RESTORE
PARCEL_RSP_RESTORE:
#endif
    lw      $1,PCR_RSP_SAVED+0($zero)
    lw      $2,PCR_RSP_SAVED+4($zero)
    lw      $3,PCR_RSP_SAVED+8($zero)
    lw      $4,PCR_RSP_SAVED+12($zero)
    nop
    nop
PARCEL_RSP_BREAK:
    break   0
    nop
PARCEL_RSP_END:
