    .section .rodata.rdp_vi_pre_yield_rsp,"a",@progbits
    .set noreorder
    .balign 8
    .globl rdp_vi_pre_yield_rsp, rdp_vi_pre_yield_rsp_end, rdp_vi_pre_yield_resume
rdp_vi_pre_yield_rsp:
    lw      $8, 4($0)       /* First mapped burst. */
    mtc0    $8, $9
1:
    mfc0    $8, $4
    andi    $8, $8, 0x0400  /* SIG3 releases the second burst. */
    beqz    $8, 1b
     nop
    lw      $8, 8($0)
    mtc0    $8, $9
2:
    mfc0    $8, $4
    andi    $8, $8, 0x0080  /* Wait for the CPU to finish its pre-yield sample. */
    beqz    $8, 2b
     nop
    ori     $8, $0, 0x5000  /* Set SIG1 and SIG2 for a yielded BREAK. */
    mtc0    $8, $4
    break   0
rdp_vi_pre_yield_resume:
    lw      $8, 0($0)       /* Resume with the final mapped burst and FullSync. */
    mtc0    $8, $9
    ori     $8, $0, 0x4000  /* Set SIG2 for final completion. */
    mtc0    $8, $4
    break   0
    nop
rdp_vi_pre_yield_rsp_end:
