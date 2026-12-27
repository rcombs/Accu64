#include "sp_narrow_store_fetch_layout.h"

    .section .rodata.sp_narrow_store_fetch,"a",@progbits
    .balign 32
    .globl snf_images
snf_images:

    /* The store always occupies DMEM +0x800. Keep the read and its
       consumer adjacent, and exchange the two NOPs with that pair. */
    .macro fetch_store write, follower, gap
.Limage\@:
    .ifc \write,none
    nop
    .else
    \write  $a0,0($a1)
    .endif
    .if \gap
    nop
    nop
    .endif
    .ifc \follower,reg
    andi    $t2,$a0,255
    .else
    lbu     $t2,\follower($a1)
    .endif
    or      $v0,$t2,$zero
    .if !\gap
    nop
    nop
    .endif
    jr      $ra
     nop
    .org .Limage\@+SNL_BODY_BYTES
    .endm

    .macro fetch_group gap
    fetch_store none,reg,\gap
    fetch_store sb,reg,\gap
    fetch_store sw,reg,\gap
    fetch_store none,0,\gap
    fetch_store sb,0,\gap
    fetch_store sw,0,\gap
    fetch_store none,4,\gap
    fetch_store sb,4,\gap
    fetch_store sw,4,\gap
    .endm

    fetch_group 0
    fetch_group 1

    .globl snf_loops
snf_loops:
    /* The branch target is the fallthrough after the delay slot in
       both cases. The byte's low bit selects execution or annulment.
       The integer witness counts the selected load bits independently
       of the exactly representable FP accumulator. */
    .macro fetch_loop add
.Lloop_image\@:
    mtc1    $zero,$f0
    lui     $t2,0x3f80
    mtc1    $t2,$f2
    addiu   $t6,$zero,SNL_ITERATIONS
    move    $t3,$zero
1:  lbu     $t2,0($a1)
    andi    $t2,$t2,1
    bnel    $t2,$zero,2f
    .if \add
     add.s  $f0,$f0,$f2
    .else
     nop
    .endif
2:  addu    $t3,$t3,$t2
    addiu   $t6,$t6,-1
    bnez    $t6,1b
     nop
    mfc1    $v0,$f0
    jr      $ra
     or     $v0,$v0,$t3
    .org .Lloop_image\@+SNL_BODY_BYTES
    .endm

    fetch_loop 0
    fetch_loop 1
