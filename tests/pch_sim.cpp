// Compile Haiku's actual exec_command with a deterministic register model.
// No MMIO, kernel calls, timers or physical devices on the build host.
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <deque>
#include <vector>
#include "pch_i2c_hardware.h"
using uint8 = uint8_t;
using uint16 = uint16_t;
#include "operations.inc"
using uint32 = uint32_t;
using int32 = int32_t;
using addr_t = uintptr_t;
using bigtime_t = int64_t;
using status_t = int;
using i2c_bus_cookie = void*;
enum { B_OK = 0, B_BUSY = -1, B_BAD_VALUE = -2, B_ERROR = -3, B_RELATIVE_TIMEOUT = 4 };
#define TRACE(...)
#define ERROR(...)
#define CALLED()
struct pch_i2c_sim_info {
    addr_t registers = 0;
    bool readwait = false, probookRx = true;
    int32 busy = 0;
    unsigned tx_fifo_depth = 32, rx_fifo_depth = 32;
};
int atomic_test_and_set(int* p, int val, int expect) {
    int old = *p;
    if (old == expect) *p = val;
    return old;
}
void atomic_set(int* p, int val) { *p = val; }
static void enable_device(pch_i2c_sim_info*, bool) {}

struct Model {
    pch_i2c_sim_info bus;
    bigtime_t now = 0;
    uint32 mask = 0, errors = 0;
    unsigned issued = 0, consumed = 0, stop = 0, waits = 0;
    bool instant = true, abort = false, blocked = false;
    std::deque<uint8> tx, rx;
    void arrive() {
        if (abort) { errors |= PCH_IC_INTR_STAT_TX_ABRT; return; }
        if (blocked || tx.empty()) return;
        if (rx.size() == bus.rx_fifo_depth) errors |= PCH_IC_INTR_STAT_RX_OVER;
        else rx.push_back(tx.front());
        tx.pop_front();
    }
} m;

bigtime_t system_time() { return m.now; }
void snooze(bigtime_t us) { m.now += us; }
void write32(addr_t reg, uint32 val) {
    switch (reg) {
        case PCH_IC_INTR_MASK: m.mask = val; break;
        case PCH_IC_DATA_CMD:
            assert(val & PCH_IC_DATA_CMD_READ);
            assert(!m.stop);
            if (m.tx.size() >= m.bus.tx_fifo_depth)
                m.errors |= PCH_IC_INTR_STAT_TX_OVER;
            m.tx.push_back(uint8(m.issued++));
            if (val & PCH_IC_DATA_CMD_STOP) m.stop = m.issued;
            if (m.instant) m.arrive();
            break;
    }
}
uint32 read32(addr_t reg) {
    switch (reg) {
        case PCH_IC_RXFLR: return m.rx.size();
        case PCH_IC_TXFLR: return m.tx.size();
        case PCH_IC_RAW_INTR_STAT: return m.errors;
        case PCH_IC_DATA_CMD: {
            assert(!m.rx.empty());
            uint8 byte = m.rx.front();
            m.rx.pop_front();
            m.consumed++;
            return byte;
        }
        default: return 0;
    }
}
struct ConditionVariableEntry {
    int Wait(int, bigtime_t us) {
        assert(++m.waits < 10000);
        // Model a missed notification. Bytes can still arrive during sleep.
        m.now += us;
        m.arrive();
        return B_ERROR;
    }
    int Wait(void*, int flags, bigtime_t us) { return Wait(flags, us); }
};
struct ConditionVariable {
    void Add(ConditionVariableEntry*) {}
    void Publish(void*, const char*) {}
    void Unpublish() {}
};
#include "ProBookRx.h"
#include "ProBookRead.h"
#include "exec_command.inc"

static int transfer(unsigned bytes) {
    std::vector<uint8> data(bytes + 2, 0xab);
    status_t err = exec_command(&m.bus, I2C_OP_READ_STOP, 0x15, nullptr, 0, &data[1], bytes);
    assert(!m.bus.busy && data.front() == 0xab && data.back() == 0xab);
    if (err == B_OK) {
        assert(m.issued == bytes && m.stop == bytes && m.consumed == bytes);
        for (unsigned i = 0; i < bytes; i++) assert(data[i + 1] == uint8(i));
    }
    return err;
}
int main() {
    for (unsigned length : {16u, 64u}) {
        m = Model();
        m.bus.probookRx = false;
        assert(transfer(length) == B_OK);
        assert(m.now == (length == 16 ? 500000 : 1000000));
        const auto before = m.now;
        m = Model();
        assert(transfer(length) == B_OK && !m.waits);
        printf("%u bytes, simulated wait %lld -> %lld us\n", length,
            (long long)before, (long long)m.now);
    }
    // Negative control. A larger TX FIFO cannot compensate for a small
    // RX FIFO if the controller returns all requested bytes before we drain it.
    m = Model();
    m.bus.probookRx = false;
    m.bus.rx_fifo_depth = 4;
    assert(transfer(16) == B_ERROR && (m.errors & PCH_IC_INTR_STAT_RX_OVER));
    m = Model();
    m.bus.rx_fifo_depth = 4;
    assert(transfer(16) == B_OK && !m.errors);
    for (unsigned tx : {4, 16, 32})
        for (unsigned rx : {4, 8, 32})
            for (bool instant : {false, true})
                for (unsigned size : {1, 3, 4, 15, 33, 64, 255, 513}) {
                    m = Model();
                    m.bus.tx_fifo_depth = tx;
                    m.bus.rx_fifo_depth = rx;
                    m.instant = instant;
                    assert(transfer(size) == B_OK);
                    assert(!m.errors && !m.mask);
                }
    m = Model();
    m.abort = true;
    assert(transfer(8) == B_ERROR && !m.mask && m.now <= 2000);
    m = Model();
    m.blocked = true;
    assert(transfer(8) == B_ERROR && !m.mask && m.now == 500000);
}
