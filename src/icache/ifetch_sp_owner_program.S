    .set push
    .set noreorder
    .set noat
    .section .rodata.ifetch_sp_owner,"a",@progbits
    .balign 4
    .globl owner_image, owner_tail, owner_store
owner_image:
    .rept 12
    ori     $v0,$zero,0x2718
    ori     $v1,$zero,0xba93
    .endr
owner_tail:
    jr      $ra
     ori    $a1,$zero,0x54bc
owner_store:
    sw      $s6,0($s3)
    .set pop
