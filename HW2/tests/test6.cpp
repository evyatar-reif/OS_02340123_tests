#include "extra_test.h"

#include <fcntl.h>

using namespace extra;

namespace {

void hello_log() {
    const int log = open("/dev/kmsg", O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    checked(log, "open /dev/kmsg");
    checked(lseek(log, 0, SEEK_END), "seek to the end of /dev/kmsg");
    eq(syscall(333), 0, "hello");

    // Kernel log records have a metadata header followed by the message line.
    bool found = false;
    for (int i = 0; i < 256; ++i) {
        char buffer[16384];
        const ssize_t size = read(log, buffer, sizeof(buffer));
        if (size == -1 && errno == EAGAIN) {
            break;
        }
        checked(size, "read /dev/kmsg");
        const std::string record(buffer, size);
        const auto header = record.find(';');
        if (header == std::string::npos) {
            continue;
        }
        const auto end = record.find('\n', header + 1);
        if (record.substr(header + 1, end - header - 1) == "Hello, World!") {
            found = true;
            break;
        }
    }
    close(log);
    expect(found, "hello did not add a Hello, World! kernel log record");
}

void hello_at_rank_zero() {
    drop_privileges();
    assign_rank(0, 0);
    for (int i = 0; i < 32; ++i) {
        eq(syscall(333), 0, "unprivileged hello");
    }
    eq(get_rank(0), 0, "rank after 32 calls");
}

void set_negative_pid() {
    error(set_rank(-getpid(), 1), EINVAL, "set_rank with negative PID");
}

void set_out_of_range() {
    assign_rank(0, 2);
    error(set_rank(0, -1), EINVAL, "set rank below zero");
    eq(get_rank(0), 2, "rank after the negative request");
    error(set_rank(0, 4), EINVAL, "set rank above three");
    eq(get_rank(0), 2, "rank after the oversized request");
}

void set_invalid_before_lookup() {
    error(set_rank(missing_pid(), 4), EINVAL, "invalid rank and missing PID");
}

void set_missing_pid() {
    error(set_rank(missing_pid(), 1), ESRCH, "set rank of a reaped PID");
}

void get_negative_pid() {
    error(get_rank(-getpid()), EINVAL, "get_rank with negative PID");
}

void get_across_users() {
    assign_rank(0, 2);
    const pid_t root_parent = getpid();
    Child reader([&](const Peer &) {
        drop_privileges();
        assign_rank(0, 0);
        eq(get_rank(root_parent), 2, "non-root reader gets root parent's rank");
    });
    reader.wait();
}

void get_zombie_rank() {
    Child child([](const Peer &) { assign_rank(0, 1); });
    const pid_t pid = child.pid();
    wait_zombie(pid);
    eq(get_rank(pid), 1, "zombie's rank");
    child.wait();
    error(get_rank(pid), ESRCH, "reaped process's rank");
}

void nonroot_sets_self() {
    assign_rank(0, 2);
    drop_privileges();
    assign_rank(getpid(), 1);
    eq(get_rank(0), 1, "rank after lowering");
    eq(set_rank(0, 1), 0, "unprivileged assignment to the same rank");
    error(set_rank(getpid(), 2), EPERM, "unprivileged self-raise");
    eq(get_rank(0), 1, "rank after the denied self-raise");
}

void nonroot_raises_direct_child() {
    assign_rank(0, 2);
    drop_privileges();
    Child child([](const Peer &peer) {
        assign_rank(0, 0);
        peer.notify();
        peer.await();
        eq(get_rank(0), 2, "child sees its raised rank");
    });
    child.peer().await();
    eq(set_rank(child.pid(), 2), 0, "raise direct child to caller's rank");
    child.finish();
    eq(get_rank(0), 2, "parent's rank");
}

void nonroot_cannot_grant_higher_rank() {
    assign_rank(0, 2);
    drop_privileges();
    Child child([](const Peer &peer) {
        assign_rank(0, 1);
        peer.notify();
        peer.await();
        eq(get_rank(0), 1, "child's rank after the denied raise");
    });
    child.peer().await();
    error(set_rank(child.pid(), 3), EPERM, "raise direct child above caller");
    child.finish();
}

void nonroot_cannot_lower_higher_child() {
    assign_rank(0, 3);
    drop_privileges();
    Child child([](const Peer &peer) {
        peer.notify();
        peer.await();
        eq(get_rank(0), 3, "child's rank after the denied demotion");
    });
    child.peer().await();
    assign_rank(0, 1);
    error(set_rank(child.pid(), 0), EPERM, "demote a higher-ranked child");
    child.finish();
}

void nonroot_cannot_set_grandchild() {
    assign_rank(0, 2);
    drop_privileges();
    Child child([](const Peer &parent) {
        Child grandchild([](const Peer &peer) {
            assign_rank(0, 1);
            peer.notify();
            peer.await();
            eq(get_rank(0), 1, "grandchild's rank after the denied change");
        });
        grandchild.peer().await();
        parent.send(grandchild.pid());
        parent.await();
        grandchild.finish();
    });
    const pid_t grandchild = child.peer().receive();
    error(set_rank(grandchild, 0), EPERM, "change a grandchild's rank");
    child.finish();
}

void root_sets_ancestor() {
    assign_rank(0, 2);
    const pid_t parent = getpid();
    Child child([&](const Peer &) {
        assign_rank(0, 0);
        eq(set_rank(parent, 3), 0, "root at rank zero raises its parent");
        eq(get_rank(0), 0, "root child's own rank");
    });
    child.wait();
    eq(get_rank(0), 3, "parent observes change by child");
}

}  // namespace

int main() {
    return run_cases(1, {
        {"hello appends a kernel log record", hello_log},
        {"hello is repeatable for a non-root caller at rank zero", hello_at_rank_zero},
        {"set_rank rejects a negative PID", set_negative_pid},
        {"set_rank rejects ranks outside 0 through 3 without changing state", set_out_of_range},
        {"set_rank validates rank before looking up PID", set_invalid_before_lookup},
        {"set_rank reports a reaped PID", set_missing_pid},
        {"get_rank rejects a negative PID", get_negative_pid},
        {"get_rank permits reading across user IDs", get_across_users},
        {"get_rank retains a zombie's rank until reaping", get_zombie_rank},
        {"non-root can lower or retain its own rank", nonroot_sets_self},
        {"non-root can raise a direct child up to its own rank", nonroot_raises_direct_child},
        {"non-root cannot grant a child a rank above its own", nonroot_cannot_grant_higher_rank},
        {"non-root cannot demote a higher-ranked direct child", nonroot_cannot_lower_higher_child},
        {"non-root cannot change a grandchild's rank", nonroot_cannot_set_grandchild},
        {"root can raise the rank of its ancestor from rank zero", root_sets_ancestor},
    });
}
