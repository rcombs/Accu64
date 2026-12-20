    .section .rodata.accu64.after_timing.sp_response_address,"a",@progbits
    .balign 16
    .globl sp_response_address,sp_response_address_early,sp_response_address_offer
    .globl sp_response_address_slots,sp_response_address_end
sp_response_address:
    lw      $8,0($zero)
    lw      $9,4($zero)
    ori     $10,$zero,RESPONSE_DESTINATION
    ori     $15,$zero,RESPONSE_SHAM_VALUE
    mtc0    $10,$0
sp_response_address_early:
    mtc0    $8,$1
    /* At delay 88, #1468 executes five setup slots and 88 three-slot
       loop iterations between its address write and its offer. */
    .rept RESPONSE_ADDRESS_GAP - 1
    nop
    .endr
    nop                         /* Adjacent arm moves the address write here. */
sp_response_address_offer:
    mtc0    $9,$2
sp_response_address_slots:
    .rept RESPONSE_MAX_GAP + 1
    nop
    .endr
    sw      $15,8($zero)
    break
     nop
sp_response_address_end:
    /* The spacing profile moves only the address write and the single tap. */
    .if sp_response_address_early - sp_response_address != 0x014 || \
        sp_response_address_offer - sp_response_address != 0x44c || \
        sp_response_address_slots - sp_response_address != 0x450 || \
        sp_response_address_end - sp_response_address - 4 != 0x55c
    .error "SP DMA spacing landmark moved"
    .endif
