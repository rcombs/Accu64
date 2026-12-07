/* Keep the command and test data addresses from the qualified two-upload cart. */
SECTIONS {
    .load_pipe_buffers 0x80023040 (NOLOAD) : {
        KEEP(*(.load_pipe.auxiliary))
        . = 0x80;
        KEEP(*(.load_pipe.commands))
        . = 0x2c0;
        KEEP(*(.load_pipe.frame))
        . = 0x740;
        KEEP(*(.load_pipe.seed))
        . = 0xfc0;
        KEEP(*(.load_pipe.source))
    }
}
INSERT BEFORE .bss;
