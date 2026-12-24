#ifndef ACCU64_VR4300_REUSE_LOOP_INC
#define ACCU64_VR4300_REUSE_LOOP_INC

    /* The four dependent loads and both store slots are shared by the
       full walk and the copied cut images (VR4300 UM §11.3.2). */
    .macro reuse_loop head, back, dirty
\head:
    lw      $t1,0($a0)
\head\()_after_a:
    .if \dirty
      sw    $t0,8($a0)
    .else
      nop
    .endif
    lw      $t2,0($t1)
\head\()_after_c:
    ori     $t7,$t0,0x8000
    lw      $t3,0($t2)
\head\()_after_b:
    .if \dirty
      sw    $t7,8($t2)
    .else
      nop
    .endif
    addiu   $t0,$t0,-1
\head\()_branch:
    bnez    $t0,\back
     lw     $a0,0($t3)
    .endm

#endif
