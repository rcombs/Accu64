#include "cart_vi_store_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.cart_vi_store,"a",@progbits
    .balign 32
#include "cart_vi_store_call.inc"

    cvs_call cvs_runner

    /* VR4300 UM §4.3 describes the load-to-consumer interlock. Changing
       only the SW data register retains the same address, value and PC
       offset. No stamp or other opcode intrudes between LW and SW. */
    .macro cvs_pair arm,addr,expected,loaded,offset
    .if \arm == 0
    or      \loaded,\expected,$zero
    .else
    lw      \loaded,0(\addr)
    .endif
    .if \arm == 2
    sw      \expected,\offset($a0)
    .elseif \arm == 3
    sw      \loaded,\offset($a0)
    .else
    nop
    .endif
    .endm

    .macro cvs_variant arm,long
.Lcvs_variant\@:
    .rept CDS_COPIES
9:
    mfc0    $t2,$9
    cvs_pair \arm,$s1,$s8,$v0,0
    cvs_pair \long*\arm,$s2,$gp,$v1,4
    cvs_pair \long*\arm,$s3,$t5,$a2,8
    cvs_pair \long*\arm,$s4,$t8,$a3,12
    mfc0    $t4,$9
    jr      $ra
     nop
    .if .-9b != CVS_COPY
    .error "CVS body size differs from its fixed stride"
    .endif
    .endr
    .endm

    .globl cvs_blocks,cvs_blocks_end
    .balign 16
cvs_blocks:
    cvs_variant 0,0
    cvs_variant 1,0
    cvs_variant 2,0
    cvs_variant 3,0
    cvs_variant 0,1
    cvs_variant 1,1
    cvs_variant 2,1
    cvs_variant 3,1
cvs_blocks_end:

    /* Same twelve opcodes and registers as CVS1. Independent SW always
       takes its operand from the primed register. VR4300 UM §§4.3 and 4.9
       separate load use from write buffering. The next opcode is a cart
       fetch in every case, even when the next data LW is replaced. */
    .macro cvs_mask_pair loads,stores,slot,addr,expected,loaded
    .if (\loads >> \slot) & 1
    lw      \loaded,0(\addr)
    .else
    or      \loaded,\expected,$zero
    .endif
    .if (\stores >> \slot) & 1
    sw      \expected,4*\slot($a0)
    .else
    nop
    .endif
    .endm

    .macro cvs_mask_variant loads,stores
    .rept CDS_COPIES
9:
    mfc0    $t2,$9
    cvs_mask_pair \loads,\stores,0,$s1,$s8,$v0
    cvs_mask_pair \loads,\stores,1,$s2,$gp,$v1
    cvs_mask_pair \loads,\stores,2,$s3,$t5,$a2
    cvs_mask_pair \loads,\stores,3,$s4,$t8,$a3
    mfc0    $t4,$9
    jr      $ra
     nop
    .if .-9b != CVS_COPY
    .error "Store-mask body size differs from its fixed stride"
    .endif
    .endr
    .endm

    .globl cvs_mask_blocks,cvs_mask_blocks_end
    .balign 16
cvs_mask_blocks:
#define CVS_MASKS(loads, stores) cvs_mask_variant loads,stores
#include "cart_vi_store_masks.inc"
#undef CVS_MASKS
cvs_mask_blocks_end:
    .set pop
