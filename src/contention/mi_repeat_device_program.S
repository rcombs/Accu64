#include <regdef.h>

    .section .rodata.mi_repeat_device_program,"a",@progbits
    .balign 32
    .set noreorder

    /* The cached entry loads the line containing the MI command and its
       consuming store before either executes. The first line also holds
       SYNC and the mode read. See the pinned RDK's mi_memset.S. */
    .macro repeat_store name, op
    .balign 32
    .globl \name
\name:
    lui   t0,0xa430
    beqz  a2,1f
     nop
    sw    a2,0(t0)
1:  \op   a1,0(a0)
    sync
    lw    v0,0(t0)
    andi  t1,v0,0x80
    beqz  t1,2f
     nop
    addiu t1,zero,0x80
    sw    t1,0(t0)
    sync
2:  jr    ra
     nop
    .endm

    repeat_store accu_repeat_device_sb, sb
    repeat_store accu_repeat_device_sw, sw
    repeat_store accu_repeat_device_sd, sd
    .globl accu_repeat_device_end
accu_repeat_device_end:
