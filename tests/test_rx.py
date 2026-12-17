from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


class Controller(unittest.TestCase):
    @unittest.skipUnless(shutil.which('g++'), 'Teste de C++ requer g++ no host')
    def test_receive_wait(self):
        program = r'''
#include <cassert>
using status_t = int; constexpr int B_OK = 0;
using uint32 = unsigned;
using bigtime_t = long long;
using addr_t = unsigned long;
struct pch_i2c_sim_info { addr_t registers; bool readwait; };
enum { PCH_IC_RAW_INTR_STAT = 16, PCH_IC_INTR_STAT_TX_ABRT = 32,
    PCH_IC_INTR_STAT_RX_OVER = 64, PCH_IC_INTR_STAT_TX_OVER = 128 };
enum { PCH_IC_INTR_MASK = 1, PCH_IC_RXFLR, PCH_IC_INTR_STAT_RX_FULL, B_RELATIVE_TIMEOUT };
static bool published, armed;
static uint32 fifo, mask;
static int scenario;
static bigtime_t now;
bigtime_t system_time() { return now; }
uint32 read32(addr_t reg) { if (reg == PCH_IC_RAW_INTR_STAT) return 0; assert(reg == PCH_IC_RXFLR); return fifo; }
void write32(addr_t reg, uint32 val) {
    assert(reg == PCH_IC_INTR_MASK);
    mask = val;
    if (val) {
        assert(armed && published && val == PCH_IC_INTR_STAT_RX_FULL);
        if (scenario == 1) fifo = 8;  // Arrives between Add and Wait.
    }
}
struct ConditionVariableEntry {
    ~ConditionVariableEntry() { armed = false; }
    int Wait(int flag, bigtime_t delay) {
        assert(armed && published && flag == B_RELATIVE_TIMEOUT);
        assert(delay > 0 && delay <= 2000);
        now += delay;
        if (scenario == 2) fifo = 7;  // Data arrived without an interrupt.
        if (scenario == 3 && now >= 6000) fifo = 2;  // Earlier wakes were spurious.
        return -1;
    }
};
struct ConditionVariable {
    void Publish(bool*, const char*) { assert(!published); published = true; }
    void Add(ConditionVariableEntry*) { assert(!armed); armed = true; }
    void Unpublish() { assert(!armed); published = false; }
};
#include "ProBookRx.h"
int main() {
    pch_i2c_sim_info bus{};
    uint32 expected[] = {4, 8, 7, 2, 0};
    bigtime_t elapsed[] = {0, 0, 2000, 6000, 500000};
    for (scenario = 0; scenario < 5; ++scenario) {
        now = 0;
        fifo = scenario == 0 ? 4 : 0;
        bigtime_t interval = 2000;
        assert(ProBookWaitForRx(&bus, 500000, interval) == expected[scenario]);
        assert(interval == (scenario == 2 || scenario == 3 ? 250 : 2000));
        assert(now == elapsed[scenario] && !armed && !published && mask == 0);
    }
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'rx'
            subprocess.run(['g++', '-std=c++17', '-Wall', '-Werror', '-I',
                            Path(__file__).resolve().parents[1] / 'native',
                            '-x', 'c++', '-', '-o', path], input=program, text=True, check=True)
            subprocess.run([path], check=True)
