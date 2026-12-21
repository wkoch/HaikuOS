// Private socket pair inherited before initializing either Vulkan device.
// Stop-and-wait intentionally bounds the number of outstanding surfaces.
#pragma once
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
extern "C" {
#include <libavutil/ProBookWire.h>
}

namespace transport {
struct Handles {
    int fd[2] = {-1, -1};
    Handles() = default;
    Handles(const Handles&) = delete;
    Handles& operator=(const Handles&) = delete;
    ~Handles() { for (int f : fd) if (f >= 0) close(f); }
};

struct Ack {
    uint64_t index, timeline;
};

inline void Check(bool ok, int line)
{
    if (!ok) {
        fprintf(stderr, "Surface IPC failed at %d (errno %d)\n", line, errno);
        throw 1;
    }
}
#define IPC_CHECK(ok) transport::Check((ok), __LINE__)

inline void Wait(int channel, short events)
{
    pollfd p = {channel, events, 0};
    int n;
    do n = poll(&p, 1, 15000); while (n < 0 && errno == EINTR);
    IPC_CHECK(n > 0 && (p.revents & (events | POLLHUP)));
}

inline void Transfer(int channel, void* buffer, size_t size, bool write)
{
    auto* data = static_cast<unsigned char*>(buffer);
    while (size) {
        Wait(channel, write ? POLLOUT : POLLIN);
        ssize_t n = write ? send(channel, data, size, 0) : recv(channel, data, size, 0);
        if (n < 0 && errno == EINTR) continue;
        IPC_CHECK(n > 0);
        size -= n;
        data += n;
    }
}

inline void Send(int channel, PBWire& wire, const Handles& handles, bool split = false)
{
    if (wire.reuse) {
        IPC_CHECK(handles.fd[0] < 0 && handles.fd[1] < 0 && pb_cacheable(&wire));
        Transfer(channel, &wire, sizeof(wire), true);
        return;
    }
    alignas(cmsghdr) unsigned char control[CMSG_SPACE(2*sizeof(int))]{};
    iovec io = {&wire, split ? size_t(1) : sizeof(wire)};
    msghdr msg{};
    msg.msg_iov = &io;
    msg.msg_iovlen = 1;
    msg.msg_control = control;
    msg.msg_controllen = sizeof(control);
    auto* header = CMSG_FIRSTHDR(&msg);
    header->cmsg_level = SOL_SOCKET;
    header->cmsg_type = SCM_RIGHTS;
    header->cmsg_len = CMSG_LEN(sizeof(handles.fd));
    memcpy(CMSG_DATA(header), handles.fd, sizeof(handles.fd));
    Wait(channel, POLLOUT);
    ssize_t n;
    do n = sendmsg(channel, &msg, 0); while (n < 0 && errno == EINTR);
    IPC_CHECK(n > 0);
    Transfer(channel, reinterpret_cast<unsigned char*>(&wire)+n, sizeof(wire)-n, true);
}

inline bool Receive(int channel, PBWire& wire, Handles& handles)
{
    alignas(cmsghdr) unsigned char control[CMSG_SPACE(2*sizeof(int))]{};
    iovec io = {&wire, sizeof(wire)};
    msghdr msg{};
    msg.msg_iov = &io;
    msg.msg_iovlen = 1;
    msg.msg_control = control;
    msg.msg_controllen = sizeof(control);
    Wait(channel, POLLIN);
    ssize_t n;
    do n = recvmsg(channel, &msg, 0); while (n < 0 && errno == EINTR);
    if (!n) return false;
    IPC_CHECK(n > 0);
    size_t count = 0;
    for (auto* c = CMSG_FIRSTHDR(&msg); c; c = CMSG_NXTHDR(&msg, c)) {
        IPC_CHECK(c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS &&
            c->cmsg_len >= CMSG_LEN(0));
        for (size_t i = 0; i + sizeof(int) <= c->cmsg_len - CMSG_LEN(0); i += sizeof(int)) {
            int fd;
            memcpy(&fd, CMSG_DATA(c)+i, sizeof(fd));
            if (count < 2) handles.fd[count] = fd;
            else close(fd);
            ++count;
        }
    }
    IPC_CHECK(!(msg.msg_flags & (MSG_TRUNC | MSG_CTRUNC)));
    Transfer(channel, reinterpret_cast<unsigned char*>(&wire)+n, sizeof(wire)-n, false);
    IPC_CHECK((!wire.reuse && count == 2) ||
        (wire.reuse == 1 && count == 0 && pb_cacheable(&wire)));
    return true;
}

template<class Producer, class Consumer>
int Run(Producer produce, Consumer consume)
{
    signal(SIGPIPE, SIG_IGN);
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair)) return 1;
    fflush(stdout);
    pid_t child = fork();
    if (child < 0) {
        close(pair[0]);
        close(pair[1]);
        return 1;
    }
    close(pair[child ? 1 : 0]);
    int rc = 0;
    try {
        if (child) produce(pair[0]);
        else consume(pair[1]);
    } catch (int code) {
        rc = code;
    }
    close(pair[child ? 0 : 1]);
    if (!child) {
        fflush(stdout);
        _exit(rc);
    }
    int status;
    pid_t result;
    do result = waitpid(child, &status, 0); while (result < 0 && errno == EINTR);
    if (result != child || !WIFEXITED(status)) return 1;
    return rc ? rc : WEXITSTATUS(status);
}

// Exercise the actual kernel transport even in guests without a physical GPU.
// Distinguishable file descriptions also catch swapped or missing descriptors.
inline int SelfTest()
{
    int rc = Run([](int channel) {
        for (unsigned i = 0; i < 128; ++i) {
            PBWire wire{};
            wire.index = i;
            wire.timeline = (1ULL << 40) + i;
            Handles h;
            wire.serial = 1 + i/2;
            wire.size = PB_SLOT_BYTES;
            wire.reuse = i % 2;
            if (!wire.reuse) {
                h.fd[0] = open("/dev/null", O_RDONLY);
                h.fd[1] = open("/dev/zero", O_RDONLY);
            }
            Send(channel, wire, h, i % 4 == 2);
            Ack ack{};
            Transfer(channel, &ack, sizeof(ack), false);
            IPC_CHECK(ack.index == i && ack.timeline == wire.timeline + 1);
        }
    }, [](int channel) {
        unsigned i = 0;
        PBWire previous{};
        for (;;) {
            PBWire wire;
            Handles h;
            if (!Receive(channel, wire, h)) break;
            char c = 1;
            IPC_CHECK(wire.index == i && wire.reuse == i % 2);
            if (wire.reuse) {
                IPC_CHECK(pb_matches(&previous, &wire) && wire.timeline > previous.timeline &&
                    h.fd[0] < 0 && h.fd[1] < 0);
            } else {
                IPC_CHECK(read(h.fd[0], &c, 1) == 0 && read(h.fd[1], &c, 1) == 1 && c == 0);
                previous = wire;
            }
            Ack ack{i++, wire.timeline + 1};
            Transfer(channel, &ack, sizeof(ack), true);
        }
        IPC_CHECK(i == 128);
    });
    if (!rc) puts("surface_ipc messages=128 descriptors=128 split=32 reuse=64");
    return rc;
}
} // namespace transport
