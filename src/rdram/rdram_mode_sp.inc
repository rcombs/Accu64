    .macro count dest
    mfc0  \dest,$9
    nop
    nop
    .endm

    .macro after base, delay
.Lafter\@:
    count $t7
    subu  $t8,$t7,\base
    sltiu $t8,$t8,\delay
    bne   $t8,$zero,.Lafter\@
     nop
    .endm

    .macro sample lo,hi,value,read=1,address=$a0
    count $t5
    sw    $t1,0($t0)
    sync
    .if \read
    lw    $t7,0(\address)
    .else
    or    $t7,$zero,$zero
    .endif
    sw    $t2,0($t0)
    sync
    count $t6
    sw    $t5,\lo($a1)
    sw    $t6,\hi($a1)
    sw    $t7,\value($a1)
    .endm
