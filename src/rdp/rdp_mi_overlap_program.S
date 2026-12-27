#include "rdp_fetch_resume_layout.h"

    .set push
    .set noreorder
    .section .rodata.rdp_mi_overlap_words,"a",@progbits
    .balign 4
    .globl mio_body, mio_port, mio_use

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
    .set pop
