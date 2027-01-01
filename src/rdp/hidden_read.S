/* MI_MODE SET_EBUS changes what every external CPU load returns.
 * See RDK mi.h and Snapper64 miMemory.cpp. Warm both lines on entry.
 * Keep enable / uncached word load / disable together, with no stack
 * access or branch while EBUS is active. Interrupts are masked. */
    .section .rodata.hidden_read,"a",@progbits
    .set noreorder
    .balign 32
    .globl hidden_read_image
hidden_read_image:
    cache 0x14,0($4)
    cache 0x14,32($4)
    lui $8,0xa430
    ori $9,$6,0x400
    ori $10,$6,0x200
    sync
    nop
    nop
    sw $9,0($8)
    lw $2,0($5)
    sw $10,0($8)
    sync
    jr $31
     nop
    .space 64-(.-hidden_read_image)
