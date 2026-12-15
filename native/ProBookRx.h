// AMDI0010 only. The bus lock serializes callers of exec_command.
// Arm the waiter before RX_FULL and check the FIFO even if the IRQ is lost.
static bool
ProBookRxFailed(addr_t regs)
{
    return (read32(regs + PCH_IC_RAW_INTR_STAT)
        & (PCH_IC_INTR_STAT_TX_ABRT | PCH_IC_INTR_STAT_RX_OVER
            | PCH_IC_INTR_STAT_TX_OVER)) != 0;
}

static uint32
ProBookWaitForRx(pch_i2c_sim_info* bus)
{
    const addr_t mask = bus->registers + PCH_IC_INTR_MASK;
    const addr_t level = bus->registers + PCH_IC_RXFLR;
    write32(mask, 0);
    uint32 bytes = read32(level);
    if (ProBookRxFailed(bus->registers))
        return 0;
    if (bytes != 0)
        return bytes;

    const bigtime_t deadline = system_time() + 500000;
    ConditionVariable condition;
    condition.Publish(&bus->readwait, "pch_i2c");
    while (bytes == 0) {
        ConditionVariableEntry entry;
        condition.Add(&entry);
        write32(mask, PCH_IC_INTR_STAT_RX_FULL);
        bytes = read32(level);
        const bigtime_t remaining = deadline - system_time();
        if (bytes == 0 && remaining > 0) {
            entry.Wait(B_RELATIVE_TIMEOUT, remaining < 2000 ? remaining : 2000);
            bytes = read32(level);
        }
        write32(mask, 0);
        if (ProBookRxFailed(bus->registers)) {
            bytes = 0;
            break;
        }
        if (remaining <= 0)
            break;
    }
    condition.Unpublish();
    return bytes;
}
