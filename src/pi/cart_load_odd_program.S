#include "cart_vi_store_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.cart_load_odd_image,"a",@progbits
#include "cart_vi_store_call.inc"

    /* Package the copied caller followed by twelve-opcode bodies.
       The ROM packer places the image at a 512-byte boundary. */
    cvs_call clo_runner,1
    /* Word 3, 4 or 5 contains LW or the sham. The next instruction
       changes only its source register. The loaded word and consumer
       both return in registers, with no observation between the pair. */
    .macro clo_variant gap,load,store,dependent
    .balign CDS_PAGE
9:
    mfc0    $t2,$9
    or      $v0,$s8,$zero
    .if \store
    sw      $s8,0($a0)
    .else
    nop
    .endif
    .rept \gap
    nop
    .endr
    .if \load
    lw      $v1,0($s2)
    .else
    or      $v1,$gp,$zero
    .endif
    .if \dependent
    or      $a2,$v1,$zero
    .else
    or      $a2,$gp,$zero
    .endif
    .rept 4-\gap
    nop
    .endr
    mfc0    $t4,$9
    jr      $ra
     nop
    .if .-9b != CVS_COPY
    .error "Cart load observation body must retain its page-local length"
    .endif
    .endm

    .macro clo_gap gap
    clo_variant \gap,0,0,0
    clo_variant \gap,1,0,0
    clo_variant \gap,0,0,1
    clo_variant \gap,1,0,1
    clo_variant \gap,0,1,0
    clo_variant \gap,1,1,0
    .endm

    .org clo_runner+CPW_COPY_OFF
clo_blocks:
    clo_gap 0
    clo_gap 1
    clo_gap 2
    .balign CDS_PAGE

    .macro clo_edge load,cut
    .balign CDS_PAGE
9:
    mfc0    $t2,$9
    or      $v0,$s8,$zero
    .if \cut == 0
    jr      $s1
    .else
    nop
    .endif
    /* The observed opcode stays at word 3, including in the JR slot.
       The independent consumer was initialized by the cached caller. */
    .if \load
    lw      $v1,0($s2)
    .else
    or      $v1,$gp,$zero
    .endif
    .if \cut
    .rept \cut-1
    nop
    .endr
    jr      $s1
     nop
    .endif
    .org 9b+CLO_RESUME_OFFSET
    /* Only the slot-to-cartridge arm executes this same-page redirect
       target, then continues to the already warmed cached pad. */
    jr      $s4
     nop
    .org 9b+CVS_COPY
    .endm

    .org clo_blocks+CLO_BASE_PAGES*CDS_PAGE
    cvs_call clo_edge_runner,1,1
    .org clo_edge_runner+CLO_EDGE_ROM_OFF
    .irp cut,0,1,2,0
    clo_edge 0,\cut
    clo_edge 1,\cut
    .endr
    .balign CDS_PAGE
    .set pop
