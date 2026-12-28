#include "rdp_fetch_resume_layout.h"

    .set push
    .set noreorder
    .section .rodata.rdp_mi_overlap_words,"a",@progbits
    .balign 4
    .globl mio_body, mio_port, mio_use
    .globl mir_prefix, mir_redirect, mir_return, mir_hot, mir_local, mir_next

/* One line at each of the three FRT1 body PCs. The caller saves t2
   and v0 only after the first three hot return instructions have
   sampled Count. The timetags do not consume either register. */
mio_body:
    or     $t0,$zero,$zero
    nop                         /* Port address, identical in the sham. */
    ori    $v0,$zero,FRT_MARK
    or     $t2,$zero,$zero
    nop                         /* Adjacent-use load or its sham. */
    nop                         /* Ordinary load or adjacent XOR. */
    jr     $ra
     nop                        /* Delay-slot load or its sham. */

mio_port:
    lui    $t1,0xa430
    lw     $t2,4($t1)           /* MI_VERSION */
    lui    $t1,0xa430
    lw     $t2,8($t1)           /* MI_INTR */
    lui    $t1,0xa410
    lw     $t2,16($t1)          /* DPC_CLOCK */

mio_use:
    xor    $v0,$v0,$zero
    xor    $v0,$v0,$t2

/* MIR1 uses a single fixed LW site. Form the non-consuming JR target
   in the first four words and clear t0 in the final return's slot. */
mir_prefix:
    nop                         /* LUI t8 (target). */
    nop                         /* Port address. */
    ori    $v0,$zero,FRT_MARK
    nop                         /* ORI t8 (target). */
mir_redirect:
    jr     $t8
mir_return:
    jr     $ra
     or    $t0,$zero,$zero

mir_hot:
    lui    $t8,(MIR_HOT_SUFFIX >> 16)
    ori    $t8,$t8,(MIR_HOT_SUFFIX & 0xffff)
mir_local:
    lui    $t8,(MIR_LOCAL_SUFFIX >> 16)
    ori    $t8,$t8,(MIR_LOCAL_SUFFIX & 0xffff)
mir_next:
    lui    $t8,(MIR_NEXT >> 16)
    ori    $t8,$t8,(MIR_NEXT & 0xffff)
    .set pop
