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
ProBookWaitForRx(pch_i2c_sim_info* bus, bigtime_t deadline, bigtime_t& interval)
{
    const addr_t mask = bus->registers + PCH_IC_INTR_MASK;
    const addr_t level = bus->registers + PCH_IC_RXFLR;
    write32(mask, 0);
    uint32 bytes = read32(level);
    if (ProBookRxFailed(bus->registers))
        return 0;
    if (bytes != 0)
        return bytes;

    ConditionVariable condition;
    condition.Publish(&bus->readwait, "pch_i2c");
    while (bytes == 0) {
        ConditionVariableEntry entry;
        condition.Add(&entry);
        write32(mask, PCH_IC_INTR_STAT_RX_FULL);
        bytes = read32(level);
        // An abort can arrive between the first status read and unmasking.
        // There will be no RX_FULL to wake us in that case.
        const bigtime_t remaining = deadline - system_time();
        if (!bytes && remaining > 0 && !ProBookRxFailed(bus->registers)) {
            const status_t result = entry.Wait(B_RELATIVE_TIMEOUT,
                remaining < interval ? remaining : interval);
            bytes = read32(level);
            // Lost notification with data ready. Shorten subsequent waits
            // only for this transfer. Never busy-poll a stalled controller.
            if (result == B_OK || bytes == 0)
                interval = 2000;
            else
                interval = interval == 2000 ? 250 : 100;
        }
        write32(mask, 0);
        if (ProBookRxFailed(bus->registers)) {
            bytes = 0;
            break;
        }
        if (remaining <= 0 || system_time() >= deadline) {
            bytes = 0;
            break;
        }
    }
    condition.Unpublish();
    return bytes;
}

// Register/descriptor reads use the original, independent timeout.
static inline uint32
ProBookWaitForRx(pch_i2c_sim_info* bus)
{
    bigtime_t interval = 2000;
    return ProBookWaitForRx(bus, system_time() + 500000, interval);
}
