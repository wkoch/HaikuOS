// Direct reads on AMDI0010. Each read command reserves a receive slot
// until its byte is consumed, even after it has left the transmit FIFO.
static status_t
ProBookRead(pch_i2c_sim_info* bus, uint8* data, size_t length)
{
    const addr_t regs = bus->registers;
    // One budget across all FIFO refills. Allow slow transfers and a
    // scheduling margin, without renewing 500 ms on every delayed byte.
    const bigtime_t budget = length >= 1840 ? 500000 : 40000 + length * 250;
    const bigtime_t deadline = system_time() + budget;
    bigtime_t interval = 2000;
    size_t sent = 0, consumed = 0;
    while (consumed < length) {
        // A run of ready bytes must not bypass the transaction budget.
        if (system_time() >= deadline)
            return B_ERROR;
        const uint32 queued = read32(regs + PCH_IC_TXFLR);
        if (queued > bus->tx_fifo_depth)
            return B_ERROR;
        uint32 space = bus->tx_fifo_depth - queued;
        while (sent < length && space && sent - consumed < bus->rx_fifo_depth) {
            uint32 command = PCH_IC_DATA_CMD_READ;
            if (++sent == length)
                command |= PCH_IC_DATA_CMD_STOP;
            write32(regs + PCH_IC_DATA_CMD, command);
            --space;
        }
        if (sent == consumed)
            return B_BUSY;

        const uint32 ready = ProBookWaitForRx(bus, deadline, interval);
        if (ready == 0 || ready > sent - consumed || system_time() >= deadline)
            return B_ERROR;
        for (uint32 i = 0; i < ready; ++i)
            data[consumed++] = (uint8)read32(regs + PCH_IC_DATA_CMD);
    }
    if (ProBookRxFailed(regs) || system_time() >= deadline)
        return B_ERROR;
    return B_OK;
}
