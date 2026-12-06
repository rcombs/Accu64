/* Slot, result name, read operation, register or address. Shared by C and assembly. */
#define ACCU_BOOT_ENTRY_WORDS 46
#define ACCU_BOOT_ENTRY_STAMP 0x41434254

/* First ELF instruction. Establishes the Count origin for the entries below. */
BOOT_WORD(0, count_begin, first_count, 0)
/* Sample BadVAddr before the runtime starts. Slot 38 maps to the separate ID 139 check. */
BOOT_WORD(39, cp0_badvaddr, cp0, $8)
/* Inherited interrupt, exception and coprocessor mode before _start writes Status. */
BOOT_WORD(1, cp0_status, cp0, $12)
/* Sampled exception code and pending CPU interrupt bits. Compare with MI and Status. */
BOOT_WORD(2, cp0_cause, cp0, $13)
/* The K0 field governs cacheability for subsequent accesses through KSEG0. */
BOOT_WORD(3, cp0_config, cp0, $16)
/* Low word of the loader's stack pointer. Libdragon positions it near the RAM limit. */
BOOT_WORD(4, sp, gpr, $sp)
/* Low word of the inherited link register. Compare it to the actual loader jump path. */
BOOT_WORD(5, ra, gpr, $ra)
/* Memory size published by IPL3, used as the source value for the runtime check. */
BOOT_WORD(6, flags_memsize, mmio, 0xa4000000)
/* ROM type, TV type, reset type and console type in big-endian byte order. */
BOOT_WORD(7, flags_metadata, mmio, 0xa4000008)
/* Pending RCP sources after IPL3. Compare with the masks and corresponding device status. */
BOOT_WORD(8, mi_intr, mmio, 0xa4300008)
/* Enabled MI sources. Pending and enabled bits determine whether MI signals the CPU. */
BOOT_WORD(9, mi_mask, mmio, 0xa430000c)
/* Halt, broke, interrupt-on-break and signal bits expose how IPL3 left the RSP. */
BOOT_WORD(10, sp_status, mmio, 0xa4040010)
/* Queue fullness at handoff. Compare with BUSY to identify a waiting transfer. */
BOOT_WORD(11, sp_dma_full, mmio, 0xa4040014)
/* Active transfer state. Check whether IPL3's last SP DMA drained before the jump. */
BOOT_WORD(12, sp_dma_busy, mmio, 0xa4040018)
/* Local IMEM PC. With HALT set, it shows where the loader left the sequencer. */
BOOT_WORD(13, sp_pc, mmio, 0xa4080000)
/* START latch. Read START_VALID and CURRENT to place it relative to the active range. */
BOOT_WORD(14, dpc_start, mmio, 0xa4100000)
/* Last offered END. Pair END_VALID and CURRENT with it to assess range acceptance. */
BOOT_WORD(15, dpc_end, mmio, 0xa4100004)
/* Command fetch cursor. Read STATUS and MI.DP for pipeline and completion state. */
BOOT_WORD(16, dpc_current, mmio, 0xa4100008)
/* Source, queue and busy flags explain the START, END and CURRENT tuple. */
BOOT_WORD(17, dpc_status, mmio, 0xa410000c)
/* Scanout type, filter and field controls inherited by the application. */
BOOT_WORD(18, vi_control, mmio, 0xa4400000)
/* Framebuffer base in RDRAM used by the current VI configuration. */
BOOT_WORD(19, vi_origin, mmio, 0xa4400004)
/* Framebuffer row stride in pixels. Read it with VI_ORIGIN and pixel format. */
BOOT_WORD(20, vi_width, mmio, 0xa4400008)
/* Programmed interrupt compare line. Read it with VI_CURRENT and MI's VI bit. */
BOOT_WORD(21, vi_intr, mmio, 0xa440000c)
/* Beam position and field bit at the sample. Compare phase in the same VI mode. */
BOOT_WORD(22, vi_current, mmio, 0xa4400010)
/* Programmed vertical period. It constrains when the beam position wraps. */
BOOT_WORD(23, vi_v_sync, mmio, 0xa4400018)
/* Horizontal visible window. An empty window can leave the beam advancing. */
BOOT_WORD(24, vi_h_start, mmio, 0xa4400024)
/* Vertical visible window. Compare with beam position to identify visible scanlines. */
BOOT_WORD(25, vi_v_start, mmio, 0xa4400028)
/* Remaining audio DMA length as exposed by AI. Compare zero LEN and BUSY independently. */
BOOT_WORD(26, ai_len, mmio, 0xa4500004)
/* BUSY and FULL characterize audio DMA and queue occupancy at this boundary. */
BOOT_WORD(27, ai_status, mmio, 0xa450000c)
/* DMA, I/O and interrupt flags identify PI activity after the ELF load. */
BOOT_WORD(28, pi_status, mmio, 0xa4600010)
/* Domain 1 cartridge access latency programmed before later PI traffic. */
BOOT_WORD(29, pi_dom1_lat, mmio, 0xa4600014)
/* Domain 1 strobe pulse width. Pair it with latency when comparing cartridge timing. */
BOOT_WORD(30, pi_dom1_pwd, mmio, 0xa4600018)
/* Domain 1 page-size encoding. It identifies where page setup is paid again. */
BOOT_WORD(31, pi_dom1_pgs, mmio, 0xa460001c)
/* Domain 1 release interval. Include it when reproducing cartridge bus timing. */
BOOT_WORD(32, pi_dom1_rls, mmio, 0xa4600020)
/* RI operating mode. Check the mode inherited after the loader's RDRAM setup. */
BOOT_WORD(33, ri_mode, mmio, 0xa4700000)
/* Resulting RI selection. The early Stage 1 row records the input to calibration. */
BOOT_WORD(34, ri_select, mmio, 0xa470000c)
/* Refresh configuration. Compare it when investigating shared RDRAM contention. */
BOOT_WORD(35, ri_refresh, mmio, 0xa4700010)
/* SI busy, error and interrupt state after the PIF handoff. Compare with MI.SI. */
BOOT_WORD(36, si_status, mmio, 0xa4800018)
/* Horizontal period and leap values affect the RDRAM refresh cadence. */
BOOT_WORD(40, vi_h_sync, mmio, 0xa440001c)
BOOT_WORD(41, vi_leap, mmio, 0xa4400020)
/* Capture the remaining burst timing and scanout scaling registers. */
BOOT_WORD(42, vi_burst, mmio, 0xa4400014)
BOOT_WORD(43, vi_v_burst, mmio, 0xa440002c)
BOOT_WORD(44, vi_x_scale, mmio, 0xa4400030)
BOOT_WORD(45, vi_y_scale, mmio, 0xa4400034)
/* Read after the register scan. Subtract the initial Count modulo 2^32. */
BOOT_WORD(37, count_end, cp0, $9)
