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
struct ConditionVariableEntry;
struct ConditionVariable {
    void Add(ConditionVariableEntry*);
    void Publish(void*, const char*) {}
    void Unpublish();
};
struct pch_i2c_sim_info {
    ConditionVariable wait_read, wait_busy;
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
    // Inject a single byte at each possible position in the transfer.
    enum Event { None, OnEnable, LostIRQ, Abort, Stall, LostThenStall, AbortOnEnable, Late,
        AbortOnDrain, LateOnDrain } event = None;
    unsigned position = 0;
    bool registered = false;
    // The controller can report a TX level larger than the FIFO depth when a
    // transfer was aborted mid-way. Expose that so ProBookRead rejects it.
    unsigned txOverflow = 0;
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
        case PCH_IC_INTR_MASK:
            m.mask = val;
            if (m.bus.probookRx && (val & PCH_IC_INTR_STAT_RX_FULL)) {
                assert(m.registered);
                if (m.event == Model::AbortOnEnable && m.position == m.consumed)
                    m.errors |= PCH_IC_INTR_STAT_TX_ABRT;
                if (m.event == Model::OnEnable && m.position == m.consumed)
                    m.arrive();
            }
            break;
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
        case PCH_IC_TXFLR: return m.tx.size() + m.txOverflow;
        case PCH_IC_RAW_INTR_STAT: return m.errors;
        case PCH_IC_DATA_CMD: {
            assert(!m.rx.empty());
            uint8 byte = m.rx.front();
            m.rx.pop_front();
            if (m.consumed == m.position) {
                if (m.event == Model::AbortOnDrain) m.errors |= PCH_IC_INTR_STAT_TX_ABRT;
                if (m.event == Model::LateOnDrain) m.now += 56000;
            }
            m.consumed++;
            return byte;
        }
        default: return 0;
    }
}
struct ConditionVariableEntry {
    ~ConditionVariableEntry() { m.registered = false; }
    int Wait(int, bigtime_t us) {
        assert(++m.waits < 10000);
        if (m.event != Model::None) {
            assert(m.registered && m.mask == PCH_IC_INTR_STAT_RX_FULL && us <= 2000);
            const bool inject = m.position == m.consumed;
            if ((inject && m.event == Model::Stall)
                || (m.event == Model::LostThenStall && m.consumed >= m.position)) {
                m.now += us;
                return B_ERROR;
            }
            if (inject && m.event == Model::Late) m.now += 56000;
            if (inject && m.event == Model::Abort) m.abort = true;
            m.arrive();
            const bool lost = (inject && m.event == Model::LostIRQ)
                || m.event == Model::LostThenStall;
            m.now += lost ? us : 25;
            return lost ? B_ERROR : B_OK;
        }
        // Model a missed notification. Bytes can still arrive during sleep.
        m.now += us;
        m.arrive();
        return B_ERROR;
    }
    int Wait(void*, int flags, bigtime_t us) { return Wait(flags, us); }
};
void ConditionVariable::Add(ConditionVariableEntry*) {
    assert(!m.registered);
    m.registered = true;
}
void ConditionVariable::Unpublish() { assert(!m.registered); }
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
#ifdef PROBOOK_PERSISTENT_CV
        // The nightly also rechecks RXFLR before sleeping on generic controllers.
        assert(m.now == 0);
#else
        assert(m.now == (length == 16 ? 500000 : 1000000));
#endif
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
    for (unsigned pos = 0; pos < 64; ++pos) {
        for (auto event : {Model::OnEnable, Model::LostIRQ, Model::Abort, Model::Stall}) {
            m = Model();
            m.instant = false;
            m.event = event;
            m.position = pos;
            const bool failed = event == Model::Abort || event == Model::Stall;
            assert(transfer(64) == (failed ? B_ERROR : B_OK));
            assert(!m.mask && !m.registered);
            if (failed) {
                assert(m.consumed == pos);
                assert(m.now == (event == Model::Stall ? 56000 : pos*25 + 25));
            } else {
                assert(!m.errors);
                assert(m.now == 63*25 + (event == Model::LostIRQ ? 2000 : 0));
            }
        }
    }
    for (unsigned pos = 0; pos < 64; ++pos) {
        for (auto event : {Model::AbortOnEnable, Model::Late}) {
            m = Model();
            m.instant = false;
            m.event = event;
            m.position = pos;
            assert(transfer(64) == B_ERROR);
            assert(!m.registered && !m.mask && m.consumed == pos);
            assert(m.waits == pos + (event == Model::Late));
        }
    }
    for (auto event : {Model::AbortOnDrain, Model::LateOnDrain}) {
        for (unsigned pos : {32u, 47u, 63u}) {
            m = Model();
            m.event = event;
            m.position = pos;
            assert(transfer(64) == B_ERROR);
            assert(m.consumed == 64 && !m.mask && !m.registered && !m.waits);
        }
    }
    puts("128 abort-on-enable and late wakeups rejected");
    printf("256 byte-position tests: early, lost IRQ, abort and stall OK\n");
    m = Model();
    m.abort = true;
    assert(transfer(8) == B_ERROR && !m.mask && m.now <= 2000);
    m = Model();
    m.blocked = true;
    assert(transfer(8) == B_ERROR && !m.mask && m.now == 42000);
    for (unsigned size : {16u, 64u}) {
        m = Model();
        m.instant = false;
        assert(transfer(size) == B_OK && m.now == 2000 + 250 + (size-2)*100);
        assert(!m.mask && !m.registered && m.waits == size);
        printf("All %u notifications missed: %lld us\n", size, (long long)m.now);
    }
    m = Model();
    m.instant = false;
    m.event = Model::LostThenStall;
    m.position = 3;
    assert(transfer(64) == B_ERROR && m.now == 56000 && m.waits <= 31);
    assert(!m.mask && !m.registered);

    // ProBookRead guards: a controller that reports more queued TX bytes than
    // its FIFO depth is inconsistent and the transfer must fail without
    // consuming anything.
    m = Model();
    m.txOverflow = 33;
    assert(transfer(8) == B_ERROR && m.consumed == 0 && !m.mask);
    // A zero-depth RX FIFO cannot hold a byte: sent stays at consumed and the
    // direct read path reports B_BUSY instead of spinning.
    m = Model();
    m.bus.rx_fifo_depth = 0;
    assert(transfer(8) == B_BUSY && m.consumed == 0 && m.issued == 0 && !m.mask);

    // The generic exec_command read path (not READ_STOP) calls the one-arg
    // ProBookWaitForRx overload when probookRx is enabled.
    m = Model();
    m.bus.probookRx = true;
    std::vector<uint8> generic(5, 0x5a);
    status_t rc = exec_command(&m.bus, I2C_OP_READ, 0x15, nullptr, 0, &generic[0], 4);
    assert(rc == B_OK && m.consumed == 4 && generic[3] == 3 && !m.mask && !m.registered);
    // With bytes already in the FIFO the overload does not wait.
    assert(m.now == 0 && !m.waits);
    // When the FIFO started empty the overload uses its 500 ms budget.
    m = Model();
    m.bus.probookRx = true;
    m.instant = false;
    std::fill(generic.begin(), generic.end(), 0x5a);
    rc = exec_command(&m.bus, I2C_OP_READ, 0x15, nullptr, 0, &generic[0], 4);
    assert(rc == B_OK && m.consumed == 4 && generic[3] == 3 && !m.mask && !m.registered);
    assert(m.waits == 4);
}
