// Exercise the same socket code without requiring Vulkan, libavutil or a GPU.
#include "Transport.h"
#include <cassert>

static void malformed(unsigned count, size_t bytes, uint32_t reuse=0)
{
    transport::Handles pair;
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair.fd) == 0);
    PBWire wire{};
    wire.serial = wire.size = 1;
    wire.reuse = reuse;
    iovec io{&wire, bytes};
    alignas(cmsghdr) unsigned char control[CMSG_SPACE(3*sizeof(int))]{};
    msghdr msg{};
    msg.msg_iov = &io;
    msg.msg_iovlen = 1;
    if (count) {
        msg.msg_control = control;
        msg.msg_controllen = CMSG_SPACE(count*sizeof(int));
        auto* c = CMSG_FIRSTHDR(&msg);
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type = SCM_RIGHTS;
        c->cmsg_len = CMSG_LEN(count*sizeof(int));
        int fds[] = {1, 1, 1};
        memcpy(CMSG_DATA(c), fds, count*sizeof(int));
    }
    assert(sendmsg(pair.fd[0], &msg, 0) == ssize_t(bytes));
    assert(shutdown(pair.fd[0], SHUT_WR) == 0);
    int next = dup(1);
    assert(next >= 0);
    close(next);
    try {
        transport::Handles h;
        transport::Receive(pair.fd[1], wire, h);
        assert(false);
    } catch (int code) {
        assert(code == 1);
    }
    int after = dup(1);
    assert(after == next);
    close(after);
}

int main()
{
    assert(transport::SelfTest() == 0);
    malformed(0, sizeof(PBWire));
    malformed(1, sizeof(PBWire));
    malformed(3, sizeof(PBWire));
    malformed(2, sizeof(PBWire)-1);
    malformed(2, sizeof(PBWire), 1);
    malformed(0, sizeof(PBWire), 2);
    PBWire entry{};
    entry.serial = 3;
    entry.size = PB_SLOT_BYTES;
    PBWire next = entry;
    next.pts = 13;
    next.timeline = 7;
    next.reuse = 1;
    next.index = 14;
    assert(pb_matches(&entry, &next));
    next.serial += PB_SLOTS;
    assert(!pb_matches(&entry, &next));
    next = entry;
    next.driver[15]++;
    assert(!pb_matches(&entry, &next));
    next = entry;
    next.coded_width++;
    assert(!pb_matches(&entry, &next));
    entry.size++;
    assert(!pb_cacheable(&entry) && !pb_matches(&entry, &entry));
    assert(transport::Run([](int){}, [](int){throw 42;}) == 42);
}
