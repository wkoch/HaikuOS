#include "ProBookTiming.h"
// Exercise the prepared Haiku wait and transfer methods with a deterministic clock.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include "ProBookPackets.h"

using status_t = int;
using bigtime_t = int64_t;
using uint8 = uint8_t;
enum { B_OK, B_BUSY, B_DEV_NOT_READY, B_INTERRUPTED, B_TIMED_OUT };
enum { B_ABSOLUTE_TIMEOUT = 1, B_CAN_INTERRUPT = 2 };
static bigtime_t now, readTime;
static void (*onWait)();
static bool interrupt, inject;
static int waits;
static int* transferLock;
static int atomic_test_and_set(int* p, int value, int expected)
{
    int old = *p;
    if (old == expected) *p = value;
    return old;
}
static void atomic_set(int* p, int value) { *p = value; }
static bigtime_t system_time() { return now; }
static int atomic_add(int* p, int n) { int old = *p; *p += n; return old; }

struct ConditionVariableEntry {
    bool notified = false;
    ConditionVariableEntry** owner = nullptr;
    ~ConditionVariableEntry() { if (owner) *owner = nullptr; }
    int Wait(int flags, bigtime_t deadline) {
        assert(flags == (B_ABSOLUTE_TIMEOUT|B_CAN_INTERRUPT));
        ++waits;
        if (interrupt) return B_INTERRUPTED;
        if (onWait) onWait();
        if (notified) return B_OK;
        assert(deadline >= now && deadline-now <= 9000);
        now = deadline;
        return B_TIMED_OUT;
    }
};
struct ConditionVariable {
    ConditionVariableEntry* entry = nullptr;
    void Add(ConditionVariableEntry* e) { assert(!entry); entry = e; e->owner = &entry; }
    void NotifyAll() {
        if (transferLock) assert(*transferLock == 0);
        if (entry) entry->notified = true;
    }
};
struct HIDReport;
struct HIDDevice {
    bool fRemoved = false;
    int fTransferScheduled = 0, reads = 0;
    bigtime_t fTransferLastschedule = 0;
    HIDReport* report = nullptr;
    status_t MaybeScheduleTransfer(HIDReport*, bigtime_t&);
    HIDReport* PollInput();
};
struct Parser {
    HIDDevice device;
    HIDDevice* Device() { return &device; }
};
struct HIDReport {
    Parser* fParser;
    int fBusyCount = 0;
    ConditionVariable fConditionVariable;
    ProBookELAN::Queue fPending;
    uint8* fCurrentReport = nullptr;
    explicit HIDReport(Parser* p) : fParser(p) { assert(fPending.Init(1)); }
    void DoneProcessing();
    status_t WaitForReport(bigtime_t timeout=INT64_MAX, const bool* pending=nullptr);
};
HIDReport* HIDDevice::PollInput()
{
    ++reads;
    now += readTime;
    assert(report->fConditionVariable.entry);
    if (inject) {
        uint8 value = 7;
        bool dropped = false;
        assert(report->fPending.Push(&value, 1, dropped) && !dropped);
        fTransferLastschedule = now+4000;
        return report;
    }
    return nullptr;
}
#include "schedule.inc"
#include "wait.inc"

int main()
{
    ProBookRetry backoff;
    const unsigned pauses[] = {4000,8000,16000,32000,50000,50000};
    for (unsigned pause : pauses) assert(backoff.Error() == pause);
    backoff.Success();
    assert(backoff.Error() == 4000);
    uint32_t bins[8] = {};
    assert(!ProBookPercentile(bins, 0, 99));
    bins[ProBookBucket(1000)] = 95;
    bins[ProBookBucket(1001)] = 3;
    bins[ProBookBucket(90000)] = 2;
    assert(ProBookPercentile(bins, 90000, 95) == 1000);
    assert(ProBookPercentile(bins, 90000, 99) == 90000);
    Parser p;
    HIDReport r(&p);
    auto& d = p.device;
    d.report = &r;
    // Previous 3 ms retries with an 8 ms minimum idle interval.
    int baselineReads = 0, baselineWaits = 0;
    bigtime_t due = 0;
    for (bigtime_t t = 0; t < 8000000; t += 3000) {
        if (t >= due) {
            ++baselineReads;
            due = t+8000;
        }
        ++baselineWaits;
    }
    while (now < 8000000) {
        assert(r.WaitForReport() == B_BUSY);
        assert(!r.fBusyCount && !d.fTransferScheduled && !r.fConditionVariable.entry);
    }
    assert(d.reads == baselineReads && waits*3 == baselineWaits && now == 8001000);
    printf("8 s idle: %d reads, waits %d -> %d (zero transaction time)\n",
        d.reads, baselineWaits, waits);
    const auto active = now;
    inject = true;
    assert(r.WaitForReport() == B_OK && *r.fCurrentReport == 7);
    assert(!r.fConditionVariable.entry && r.fBusyCount == 1);
    r.fBusyCount = 0;
    assert(r.WaitForReport() == B_BUSY && now == active+4000);
    d.fTransferLastschedule = now+50000;
    assert(r.WaitForReport() == B_BUSY && now == active+13000);
    assert(r.WaitForReport(200) == B_BUSY && now == active+13200);
    interrupt = true;
    assert(r.WaitForReport() == B_INTERRUPTED && !r.fBusyCount && !r.fConditionVariable.entry);
    interrupt = false;
    d.fTransferScheduled = 1;
    assert(r.WaitForReport() == B_BUSY && now == active+16200);
    d.fTransferScheduled = 0;
    d.fRemoved = true;
    assert(r.WaitForReport() == B_DEV_NOT_READY && !r.fBusyCount);
    d.fRemoved = false;
    const bool pending = true;
    assert(r.WaitForReport(INT64_MAX, &pending) == B_OK && r.fBusyCount == 1);
    r.fBusyCount = 0;

    // Do not sleep through a release. Verify both the wakeup and the
    // timeout when a second consumer is still processing its report.
    const auto before = now;
    r.fBusyCount = 1;
    assert(r.WaitForReport(0) == B_BUSY && now == before);
    assert(r.WaitForReport(100) == B_BUSY && now == before+100);
    static HIDReport* current = &r;
    onWait = [] { now += 80; current->DoneProcessing(); };
    assert(r.WaitForReport() == B_BUSY && now == before+180 && !r.fBusyCount);
    onWait = nullptr;
    inject = false;
    readTime = 450;
    d.fTransferLastschedule = now;
    assert(r.WaitForReport(600) == B_BUSY && now == before+780);
    d.fTransferLastschedule = now;
    assert(r.WaitForReport(300) == B_BUSY && now == before+1230);
    assert(!r.fConditionVariable.entry);
    puts("HID contention wakeup at 80 us, bounded timeouts OK");

    // A slow idle read can already have consumed the next polling interval.
    // The caller can retry at once while Wait still checks for interruption.
    for (const bigtime_t duration : {bigtime_t(9000), bigtime_t(12000)}) {
        const auto start = now;
        const int reads = d.reads;
        d.fTransferLastschedule = start;
        readTime = duration;
        assert(r.WaitForReport() == B_BUSY);
        assert(now == start + duration && d.reads == reads + 1);
        assert(!r.fBusyCount && !d.fTransferScheduled && !r.fConditionVariable.entry);
    }
    puts("9 ms and 12 ms reads: no extra 3 ms wait");
    readTime = 0;
    inject = true;

    // A sibling polling a different ID may receive our packet. Check the
    // actual release/notify order, including notification before Wait().
    HIDReport sibling(&p);
    transferLock = &d.fTransferScheduled;
    for (int i = 0; i < 512; ++i) {
        ConditionVariableEntry entry;
        r.fConditionVariable.Add(&entry);
        bigtime_t retry = 0;
        d.fTransferLastschedule = now;
        const auto start = now;
        const int reads = d.reads;
        assert(d.MaybeScheduleTransfer(&sibling, retry) == B_BUSY);
        assert(entry.notified && !d.fTransferScheduled);
        assert(entry.Wait(B_ABSOLUTE_TIMEOUT|B_CAN_INTERRUPT, retry) == B_OK);
        assert(d.MaybeScheduleTransfer(&r, retry) == B_OK && *r.fCurrentReport == 7);
        assert(now == start && d.reads == reads+1);
    }
    puts("512 sibling packets delivered after unlocking, no retry or extra read");
}
