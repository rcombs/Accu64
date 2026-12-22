struct sdc_sp_state {
    uint32_t status, pc, mem, dram, rd, wr;
};

static SDC_CODE struct sdc_sp_state sdc_sp(void)
{
    return (struct sdc_sp_state){*sp_status, *sca_pc, sca_regs[0], sca_regs[1], sca_regs[2], sca_regs[3]};
}

