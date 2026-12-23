    .set noreorder
    .section .rodata.accu64.wrapping_dma_prefix,"a",@progbits
    .balign 16
    .globl wrp_cut_image, wrp_cut_observe, wrp_cut_replay, wrp_cut_resume, wrp_cut_stamp

/* The jump at the cut stamps Count in its delay slot. Only the first
   checkpoint ends early. Before release and after the cut, replay the
   displaced original instructions and finish the uncut train. */
wrp_cut_image:
    bne     $a0,$k0,wrp_cut_replay
     subu   $k1,$k1,$a1
wrp_cut_observe:
    nop                     /* A return cut stores the loaded word after the stamp. */
    sw      $k1,4($a0)
    addiu   $2,$zero,-1
    sw      $2,64($a0)
    jr      $ra
     sw     $2,60($a0)
wrp_cut_replay:
    nop
    nop
wrp_cut_resume:
    nop
    nop
wrp_cut_stamp:
    mfc0    $k1,$9
