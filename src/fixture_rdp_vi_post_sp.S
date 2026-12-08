    .section .rodata.rdp_vi_post_sp_rsp,"a",@progbits
    .set noreorder
    .balign 8
    .globl rdp_vi_post_sp_rsp, rdp_vi_post_sp_rsp_end
rdp_vi_post_sp_rsp:
    lw      $8, 0($0)       /* Final mapped END in private DMEM. */
    mtc0    $8, $9
    ori     $8, $0, 0x4000  /* Set SIG2 to mark the completed producer. */
    mtc0    $8, $4
    break   0
    nop
rdp_vi_post_sp_rsp_end:
