#ifndef HW2_EXTRA_TEST_H_
#define HW2_EXTRA_TEST_H_

#include "utils.h"

#include <array>
#include <cstring>
#include <grp.h>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <utility>

namespace extra {

inline void expect(bool condition, const std::string &label) {
    if (!condition) {
        throw std::runtime_error(label);
    }
}

inline void eq(long actual, long expected, const std::string &label) {
    if (actual != expected) {
        throw std::runtime_error(label + " returned " + std::to_string(actual)
                                 + ", expected " + std::to_string(expected));
    }
}

inline void error(long result, int expected, const char *label) {
    const int actual = errno;
    if (result != -1 || actual != expected) {
        throw std::runtime_error(std::string(label) + " returned " + std::to_string(result)
                                 + " (errno " + std::to_string(actual)
                                 + "), expected -1 (errno "
                                 + std::to_string(expected) + ")");
    }
}

inline void checked(long result, const char *operation) {
    if (result == -1) {
        const int saved_errno = errno;
        throw std::runtime_error(std::string(operation) + ": "
                                 + std::strerror(saved_errno));
    }
}

inline void assign_rank(pid_t pid, int rank) {
    const long result = set_rank(pid, rank);
    checked(result, "set_rank during setup");
    eq(result, 0, "set_rank during setup");
}

constexpr uid_t regular_uid = 65534;

inline void drop_privileges() {
    checked(setgroups(0, nullptr), "setgroups");
    checked(setgid(65534), "setgid");
    checked(setuid(regular_uid), "setuid");
    eq(getuid(), regular_uid, "real UID");
    eq(geteuid(), regular_uid, "effective UID");
}

// One sequenced-packet socket per side. Each message is exactly one integer.
class Peer {
public:
    Peer() = default;
    explicit Peer(int fd) : fd_(fd) {}
    Peer(const Peer &) = delete;
    Peer &operator=(const Peer &) = delete;
    Peer(Peer &&other) noexcept : fd_(other.fd_) { other.fd_ = -1; }

    Peer &operator=(Peer &&other) noexcept {
        close();
        fd_ = other.fd_;
        other.fd_ = -1;
        return *this;
    }

    ~Peer() { close(); }

    void close() {
        if (fd_ != -1) {
            ::close(fd_);
            fd_ = -1;
        }
    }

    void disconnect() {
        if (fd_ != -1) {
            // Later forks may hold a copy of this endpoint.
            shutdown(fd_, SHUT_RDWR);
            close();
        }
    }

    void send(int value) const {
        const ssize_t size = ::send(fd_, &value, sizeof(value), MSG_NOSIGNAL);
        checked(size, "send to child or parent");
        eq(size, sizeof(value), "socket write size");
    }

    bool read(int &value) const {
        const ssize_t size = recv(fd_, &value, sizeof(value), 0);
        checked(size, "receive from child or parent");
        if (size == 0) {
            return false;
        }
        eq(size, sizeof(value), "socket read size");
        return true;
    }

    int receive() const {
        int value = 0;
        expect(read(value), "peer exited before sending its reply");
        return value;
    }

    void notify() const { send(0); }
    void await() const { eq(receive(), 0, "peer notification"); }

private:
    int fd_ = -1;
};

inline std::array<Peer, 2> make_channel() {
    int sockets[2];
    checked(socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sockets),
            "socketpair");
    std::array<Peer, 2> pair{{Peer(sockets[0]), Peer(sockets[1])}};
    const timeval limit = {3, 0};
    for (int fd : sockets) {
        checked(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit)),
                "setsockopt SO_RCVTIMEO");
    }
    return pair;
}

template <typename Action>
[[noreturn]] void run_child(const Action &action, const Peer &peer) {
    // A kernel timer can end a stuck fixture even if rank rules prevent cleanup
    // through kill(). A successful case releases its children explicitly.
    alarm(8);
    try {
        action(peer);
        _exit(0);
    } catch (const std::exception &failure) {
        std::cerr << "  PID " << getpid() << ": " << failure.what() << std::endl;
        _exit(1);
    }
}

inline pid_t reap(pid_t pid, int &status) {
    pid_t result;
    do {
        result = waitpid(pid, &status, 0);
    } while (result == -1 && errno == EINTR);
    return result;
}

inline void expect_child_ok(int status) {
    if (WIFSIGNALED(status)) {
        throw std::runtime_error("child terminated by signal "
                                 + std::to_string(WTERMSIG(status)));
    }
    expect(WIFEXITED(status), "child did not exit normally");
    eq(WEXITSTATUS(status), 0, "child exit status");
}

class Child {
public:
    template <typename Action>
    explicit Child(const Action &action) {
        auto channel = make_channel();
        pid_ = fork();
        checked(pid_, "fork");
        if (pid_ == 0) {
            channel[0].close();
            run_child(action, channel[1]);
        }
        peer_ = std::move(channel[0]);
    }

    Child(const Child &) = delete;
    Child &operator=(const Child &) = delete;

    ~Child() {
        peer_.disconnect();
        if (pid_ > 0) {
            int status = 0;
            reap(pid_, status);
        }
    }

    pid_t pid() const { return pid_; }
    const Peer &peer() const { return peer_; }

    void wait() {
        int status = 0;
        const pid_t result = reap(pid_, status);
        checked(result, "waitpid");
        eq(result, pid_, "waitpid");
        pid_ = -1;
        expect_child_ok(status);
    }

    void finish() {
        peer_.notify();
        wait();
    }

private:
    pid_t pid_ = -1;
    Peer peer_;
};

inline void wait_zombie(pid_t pid) {
    siginfo_t info = {};
    int result;
    do {
        result = waitid(P_PID, pid, &info, WEXITED | WNOWAIT);
    } while (result == -1 && errno == EINTR);
    checked(result, "waitid WNOWAIT");
    eq(info.si_pid, pid, "PID reported by waitid");
}

inline pid_t missing_pid() {
    const pid_t pid = dead_pid();
    expect(pid > 1, "could not obtain a reaped PID");
    return pid;
}

template <typename RankAt, typename LeafAction>
void hold_chain(const Peer &parent, int depth, int last, RankAt rank_at,
                const LeafAction &at_leaf) {
    assign_rank(0, rank_at(depth));
    if (depth == last) {
        at_leaf();
        parent.send(getpid());
        parent.await();
        return;
    }

    Child next([&](const Peer &peer) {
        hold_chain(peer, depth + 1, last, rank_at, at_leaf);
    });
    parent.send(next.peer().receive());
    parent.await();
    next.finish();
}

// A rank-2 child exits while a rank-1 grandchild is held alive. The case is
// its own subreaper, so adoption and cleanup stay within this process tree.
template <typename Before, typename After, typename InspectParent>
void with_adopted_child(Before before, After after, InspectParent inspect_parent) {
    checked(prctl(PR_SET_CHILD_SUBREAPER, 1L, 0L, 0L, 0L), "prctl subreaper");
    auto link = make_channel();
    Child former_parent([&](const Peer &parent) {
        link[0].close();
        assign_rank(0, 2);
        const pid_t orphan = fork();
        checked(orphan, "fork grandchild");
        if (orphan == 0) {
            run_child([&](const Peer &peer) {
                assign_rank(0, 1);
                inspect_parent(getppid());
                peer.send(getpid());
                peer.await();
                inspect_parent(getppid());
                peer.send(getppid());
                peer.await();
            }, link[1]);
        }
        link[1].close();
        parent.await();
    });
    link[1].close();

    const pid_t orphan = link[0].receive();
    expect(orphan > 1, "expected a live grandchild PID");
    before(former_parent.pid(), orphan);
    former_parent.peer().notify();
    wait_zombie(former_parent.pid());
    link[0].notify();
    eq(link[0].receive(), getpid(), "adopted child's parent PID");
    after(former_parent.pid(), orphan);
    link[0].notify();

    former_parent.wait();
    int status = 0;
    const pid_t result = reap(orphan, status);
    checked(result, "waitpid adopted child");
    eq(result, orphan, "waitpid adopted child");
    expect_child_ok(status);
}

inline sigset_t signal_set(int signum) {
    sigset_t signals;
    checked(sigemptyset(&signals), "sigemptyset");
    checked(sigaddset(&signals, signum), "sigaddset");
    return signals;
}

inline void block_signal(int signum) {
    const sigset_t signals = signal_set(signum);
    checked(sigprocmask(SIG_BLOCK, &signals, nullptr), "sigprocmask");
}

inline int take_signal(int signum, siginfo_t *info = nullptr) {
    const sigset_t signals = signal_set(signum);
    const timespec no_wait = {};
    const int result = sigtimedwait(&signals, info, &no_wait);
    if (result == -1 && errno == EAGAIN) {
        return 0;
    }
    checked(result, "sigtimedwait");
    return result;
}

class SignalReceiver {
public:
    // For group == 0 the receiver creates a group. A positive group joins it.
    SignalReceiver(int rank, int signum, pid_t group = -1)
        : signum_(signum), child_([=](const Peer &peer) {
            block_signal(signum);
            assign_rank(0, rank);
            if (group >= 0) {
                checked(setpgid(0, group), "setpgid for receiver");
            }
            peer.notify();
            int request = 0;
            while (peer.read(request)) {
                peer.send(take_signal(signum));
            }
        }) {
        child_.peer().await();
    }

    pid_t pid() const { return child_.pid(); }

    void expect_signal(bool delivered) const {
        child_.peer().notify();
        eq(child_.peer().receive(), delivered ? signum_ : 0,
           "pending signal at PID " + std::to_string(pid()));
    }

private:
    int signum_;
    Child child_;
};

struct Case {
    const char *name;
    void (*run)();
};

inline int run_cases(int id, std::initializer_list<Case> cases) {
    if (geteuid() != 0) {
        std::cerr << "Run these additional tests with sudo in the course VM."
                  << std::endl;
        return 1;
    }

    unsigned passed = 0;
    for (const Case &test : cases) {
        std::cout << "C" << (id < 10 ? "0" : "") << id << " " << test.name
                  << std::endl;
        try {
            Child in_isolation([&](const Peer &) { test.run(); });
            in_isolation.wait();
            ++passed;
            std::cout << "  PASS" << std::endl;
        } catch (const std::exception &failure) {
            std::cout << "  FAIL: " << failure.what() << std::endl;
        }
        ++id;
    }
    std::cout << passed << " of " << cases.size() << " cases passed" << std::endl;
    if (passed == cases.size()) {
        std::cout << "===== SUCCESS =====" << std::endl;
        return 0;
    }
    return 1;
}

}  // namespace extra

#endif  // HW2_EXTRA_TEST_H_
