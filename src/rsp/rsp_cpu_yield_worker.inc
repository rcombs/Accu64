    .macro cpu_yield_worker poll, stop
    ori     $8,$zero,YTK_ITERATIONS
    move    $9,$zero
7:
    .rept YTK_ADDITIONS
    addiu   $9,$9,1
    .endr
\poll:
    mfc0    $10,$4
    andi    $10,$10,0x80           /* SIG0, the CPU's request. */
    bnez    $10,8f
     addiu  $8,$8,-1
    bnez    $8,7b
     nop
    lui     $11,(YTK_NORMAL >> 16)
    b       9f
     ori    $11,$11,(YTK_NORMAL & 0xffff)
8:  lui     $11,(YTK_YIELDED >> 16)
    ori     $11,$11,(YTK_YIELDED & 0xffff)
9:  sw      $9,YTK_WORK($zero)
    sw      $11,YTK_RESULT($zero)
\stop:
    break
    sw      $11,YTK_GUARD($zero)
    .endm
