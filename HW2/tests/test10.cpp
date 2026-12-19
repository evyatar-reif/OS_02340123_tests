#include "extra_test.h"

using namespace extra;

namespace {

void tkill_denied() {
    SignalReceiver receiver(3, SIGUSR1);
    assign_rank(0, 1);
    error(syscall(SYS_tkill, receiver.pid(), SIGUSR1), EPERM, "tkill upward");
    error(syscall(SYS_tkill, receiver.pid(), 0), EPERM, "tkill probe upward");
    receiver.expect_signal(false);
}

void tkill_delivers() {
    SignalReceiver receiver(1, SIGUSR1);
    assign_rank(0, 2);
    eq(syscall(SYS_tkill, receiver.pid(), SIGUSR1), 0, "tkill downward");
    receiver.expect_signal(true);
}

void tgkill_denied() {
    SignalReceiver receiver(3, SIGUSR1);
    assign_rank(0, 1);
    error(syscall(SYS_tgkill, receiver.pid(), receiver.pid(), -1), EINVAL,
          "tgkill invalid signal to a higher-ranked process");
    error(syscall(SYS_tgkill, receiver.pid(), receiver.pid(), SIGUSR1), EPERM,
          "tgkill upward with a matching TGID and TID");
    receiver.expect_signal(false);
}

void tgkill_checks_group_identity() {
    SignalReceiver receiver(2, SIGUSR1);
    assign_rank(0, 1);
    error(syscall(SYS_tgkill, getpid(), receiver.pid(), SIGUSR1), ESRCH,
          "tgkill with a mismatched TGID");
    receiver.expect_signal(false);
    assign_rank(0, 2);
    eq(syscall(SYS_tgkill, receiver.pid(), receiver.pid(), SIGUSR1), 0,
       "tgkill with the correct TGID");
    receiver.expect_signal(true);
}

void sigqueue_denied() {
    const int signal = SIGRTMIN;
    SignalReceiver receiver(3, signal);
    assign_rank(0, 0);
    union sigval value = {};
    value.sival_int = 987;
    error(sigqueue(receiver.pid(), signal, value), EPERM, "sigqueue upward");
    receiver.expect_signal(false);
}

void sigqueue_payload_order() {
    const int signal = SIGRTMIN;
    const pid_t sender = getpid();
    assign_rank(0, 2);
    Child receiver([&](const Peer &peer) {
        block_signal(signal);
        assign_rank(0, 1);
        peer.notify();
        peer.await();
        for (int value : {15, 27}) {
            siginfo_t info = {};
            eq(take_signal(signal, &info), signal, "queued real-time signal");
            eq(info.si_code, SI_QUEUE, "queued signal tag");
            eq(info.si_pid, sender, "queued signal sender PID");
            eq(info.si_uid, 0, "queued signal sender UID");
            eq(info.si_value.sival_int, value, "queued payload in FIFO order");
        }
        eq(take_signal(signal), 0, "no extra real-time signal");
    });
    receiver.peer().await();
    union sigval value = {};
    for (int payload : {15, 27}) {
        value.sival_int = payload;
        eq(sigqueue(receiver.pid(), signal, value), 0, "queue a real-time signal");
    }
    receiver.finish();
}

void sigchld_from_lower_rank() {
    assign_rank(0, 3);
    block_signal(SIGCHLD);
    Child child([](const Peer &) { assign_rank(0, 1); });
    wait_zombie(child.pid());
    siginfo_t info = {};
    eq(take_signal(SIGCHLD, &info), SIGCHLD, "parent receives kernel SIGCHLD");
    eq(info.si_code, CLD_EXITED, "SIGCHLD reports normal exit");
    eq(info.si_pid, child.pid(), "SIGCHLD reports the child's PID");
    eq(info.si_status, 0, "SIGCHLD reports the child's exit status");
    child.wait();
}

void sigqueue_permission_probe() {
    SignalReceiver receiver(2, SIGRTMIN);
    union sigval value = {};
    value.sival_int = 31;
    assign_rank(0, 1);
    error(sigqueue(receiver.pid(), 0, value), EPERM, "sigqueue probe upward");
    assign_rank(0, 2);
    eq(sigqueue(receiver.pid(), 0, value), 0, "sigqueue probe at equal rank");
    receiver.expect_signal(false);
}

}  // namespace

int main() {
    return run_cases(43, {
        {"tkill blocks real signals and signal-zero probes to higher ranks", tkill_denied},
        {"tkill delivers a real signal to a lower rank", tkill_delivers},
        {"tgkill enforces rank after validating the signal number", tgkill_denied},
        {"tgkill validates the TGID and TID pair before checking rank", tgkill_checks_group_identity},
        {"sigqueue rejects a real-time signal sent to a higher rank", sigqueue_denied},
        {"sigqueue preserves ordered payloads and sender metadata", sigqueue_payload_order},
        {"kernel SIGCHLD reaches a higher-ranked parent", sigchld_from_lower_rank},
        {"sigqueue signal-zero probes check rank without queuing anything", sigqueue_permission_probe},
    });
}
