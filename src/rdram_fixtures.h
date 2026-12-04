#ifndef ACCU64_RDRAM_FIXTURES_H
#define ACCU64_RDRAM_FIXTURES_H

/* Zero-initialized timing storage placed by linker/rdram_fixtures.ld.S. */
#define ACCU_FIXED_RDRAM(name) __attribute__((section(".bss.accu64.fixed." #name)))

/* The linker places this view inside the contention test's RDP target. */
#define ACCU_AI_PCM_ALIGN 0x2000
#define ACCU_AI_PCM_BYTES 0x42000

/* Opaque triangle tests borrow the SP progress source and contention RDP target. */
#define ACCU_OPAQUE_ALIGN 0x800
#define ACCU_OPAQUE_BYTES 0x2e000
#define ACCU_OPAQUE_DEVICE_BYTES 0x200000

#endif
