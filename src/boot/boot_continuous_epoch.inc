/* Staged with the opt-in RDK loader. The short SP IMEM leaf has no
   stack traffic. Only the uninterrupted arm replaces the Count write. */
__asm__(
    ".pushsection .accu_boot_refresh,\"ax\",@progbits\n"
    ".balign 4\n"
    ".set push\n"
    ".set noreorder\n"
    ".macro clock_read dst\n"
    " lw \\dst,16($a2)\n"
    ".endm\n"
    "boot_epoch_image:\n"
    "mfc0 $t0,$9\n"
    "boot_epoch_old_a: clock_read $t1\n"
    "mfc0 $t2,$9\n"
    "boot_epoch_old_b: clock_read $t3\n"
    "mfc0 $t4,$9\n"
    /* Preserve the original adjacent Count read, dependent old store,
       Count write, new Count read and dependent new store. */
    "mfc0 $t5,$9\n"
    "sw $t5,8($a0)\n"
    "boot_epoch_write: mtc0 $zero,$9\n"
    "mfc0 $t5,$9\n"
    "sw $t5,12($a0)\n"
    "mfc0 $t5,$9\n"
    "boot_epoch_new_a: clock_read $t6\n"
    "mfc0 $t7,$9\n"
    "boot_epoch_new_b: clock_read $t8\n"
    "mfc0 $t9,$9\n"
    "sw $t0,0($a1)\n"
    "sw $t1,4($a1)\n"
    "sw $t2,8($a1)\n"
    "sw $t3,12($a1)\n"
    "sw $t4,16($a1)\n"
    "sw $t5,20($a1)\n"
    "sw $t6,24($a1)\n"
    "sw $t7,28($a1)\n"
    "sw $t8,32($a1)\n"
    "jr $ra\n"
    " sw $t9,36($a1)\n"
    "boot_epoch_end:\n"
    "boot_epoch_ops:\n"
    "clock_read $t1\n"
    "clock_read $t3\n"
    "clock_read $t6\n"
    "clock_read $t8\n"
    "move $t1,$zero\n"
    "move $t3,$zero\n"
    "move $t6,$zero\n"
    "move $t8,$zero\n"
    "boot_epoch_write_ops:\n"
    "mtc0 $zero,$9\n"
    "or $zero,$zero,$zero\n"
    ".purgem clock_read\n"
    ".set pop\n"
    ".popsection\n"
);

extern const uint32_t boot_epoch_image[], boot_epoch_end[], boot_epoch_ops[][4];
extern const uint32_t boot_epoch_old_a[], boot_epoch_old_b[], boot_epoch_new_a[], boot_epoch_new_b[];
extern const uint32_t boot_epoch_write[];
extern const volatile uint32_t boot_epoch_write_ops[];

__attribute__((noipa, far, section(".accu_boot_refresh")))
static void boot_epoch_reset(volatile struct accu_ipl3_count *count)
{
    const unsigned profile = count->magic;
    if (!accu_ipl3_epoch_profile(profile) || !(*SP_STATUS & 1) || *SP_DMA_BUSY || *SP_DMA_FULL) {
        count->magic = 0;
        count->before_reset = C0_COUNT();
        C0_WRITE_COUNT(0);
        count->after_reset = C0_COUNT();
        return;
    }
    volatile struct accu_ipl3_epoch *const trace = (void *)ACCU_IPL3_EPOCH_IMEM;
    const unsigned words = boot_epoch_end - boot_epoch_image;
    trace->magic = 0;

    volatile uint32_t *const code = (void *)ACCU_IPL3_EPOCH_CODE;
    for (unsigned i = 0; i < words; ++i)
        code[i] = boot_epoch_image[i];
    /* Stage the same four words in both arms, including the writes.
       Keep the read and sham preparation lengths equal. */
    const uint32_t *const ops = boot_epoch_ops[profile != ACCU_IPL3_EPOCH_CLOCK];
    code[boot_epoch_old_a - boot_epoch_image] = ops[0];
    code[boot_epoch_old_b - boot_epoch_image] = ops[1];
    code[boot_epoch_new_a - boot_epoch_image] = ops[2];
    code[boot_epoch_new_b - boot_epoch_image] = ops[3];
    if (accu_ipl3_epoch_pair(profile)) {
        /* Read both instruction words in both arms. Selection adds no
           profile-dependent branch or cartridge address before the leaf. */
        const uint32_t reset = boot_epoch_write_ops[0];
        const uint32_t keep = boot_epoch_write_ops[1];
        const uint32_t mask = -(uint32_t)(profile == ACCU_IPL3_EPOCH_UNBROKEN);
        code[boot_epoch_write - boot_epoch_image] = reset ^ ((reset ^ keep) & mask);
    }
    asm volatile ("sync" ::: "memory");
    ((void (*)(volatile struct accu_ipl3_count *, volatile uint32_t *, uintptr_t))ACCU_IPL3_EPOCH_CODE)(
        count, trace->old, 0xa4100000u);
    trace->profile = profile;
    trace->code = ACCU_IPL3_EPOCH_CODE;
    trace->magic = ACCU_IPL3_EPOCH_MAGIC;
}

__attribute__((noipa, far, section(".accu_boot_refresh")))
static void boot_epoch_publish(void)
{
    const volatile struct accu_ipl3_epoch *const trace = (void *)ACCU_IPL3_EPOCH_IMEM;
    volatile struct accu_ipl3_epoch *const saved = (void *)ACCU_IPL3_REFRESH_ADDRESS;
    saved->magic = 0;
    for (unsigned i = 0; i < 5; ++i) {
        saved->old[i] = trace->old[i];
        saved->new[i] = trace->new[i];
    }
    saved->profile = trace->profile;
    saved->code = trace->code;
    saved->magic = trace->magic;
}
