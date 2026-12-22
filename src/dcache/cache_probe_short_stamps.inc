    .macro sample_tag address, offset
    cache   0x05,0(\address)
    nop
    nop
    nop
    mfc0    $t5,$28
    nop
    sw      $t5,\offset($a0)
    .endm

    .macro short_read start, value, done, offset, address
    mfc0    \start,$9
    lw      \value,\offset(\address)
    or      \value,\value,$zero
    mfc0    \done,$9
    .endm
