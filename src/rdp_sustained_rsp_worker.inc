    .balign 16
    .globl SCA_WORKER_ENTRY, SCA_WORKER_BREAK, SCA_WORKER_END
SCA_WORKER_ENTRY:
    lui     $1,(SCA_SOURCE >> 16)
    lui     $2,(SCA_DEST >> 16)
    or      $3,$zero,$zero
    or      $4,$zero,$zero
    lw      $9,SCA_RSP_ENABLED($zero)
    ori     $11,$zero,SCA_WORKER_GROUPS
    or      $12,$zero,$zero

    .macro write bytes
    move    $5,$2
    ori     $6,$zero,SCA_RSP_WRITE_LOCAL
    ori     $7,$zero,\bytes-1
    bgezal  $zero,.Ltransfer
     move   $8,$zero
    addiu   $2,$2,SCA_DEST_STEP
    .endm

.Lgroup:
    move    $5,$1
    ori     $6,$zero,SCA_RSP_READ_LOCAL
    ori     $7,$zero,SCA_READ_BYTES-1
    bgezal  $zero,.Ltransfer
     ori    $8,$zero,1
    lw      $10,SCA_RSP_READ_LOCAL($zero)
    addiu   $1,$1,SCA_SOURCE_STEP
    addu    $12,$12,$10

    write   SCA_SHORT_BYTES
    write   SCA_LONG_BYTES
    write   SCA_SHORT_BYTES
    write   SCA_LONG_BYTES
    addiu   $3,$3,1
    bne     $3,$11,.Lgroup
     nop
    sw      $4,SCA_RSP_DONE($zero)
    sw      $12,SCA_RSP_SUM($zero)
SCA_WORKER_BREAK:
    break   0

.Ltransfer:
    .rept 8
    nop
    .endr
    beqz    $9,.Ldone
     nop
    mtc0    $6,$0
    mtc0    $5,$1
    beqz    $8,.Lwrite
     nop
    b       .Lbusy
     mtc0   $7,$2
.Lwrite:
    mtc0    $7,$3
.Lbusy:
    mfc0    $10,$6
    bnez    $10,.Lbusy
     nop
.Ldone:
    jr      $ra
     addiu  $4,$4,1
SCA_WORKER_END:
