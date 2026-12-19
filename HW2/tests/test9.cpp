#include "extra_test.h"

using namespace extra;

namespace {

void mixed_explicit_group() {
    SignalReceiver higher(3, SIGUSR1, 0);
    SignalReceiver equal(1, SIGUSR1, higher.pid());
    SignalReceiver lower(0, SIGUSR1, higher.pid());
    assign_rank(0, 1);
    eq(kill(-higher.pid(), SIGUSR1), 0, "send to a mixed-rank group");
    higher.expect_signal(false);
    equal.expect_signal(true);
    lower.expect_signal(true);
}

void own_process_group() {
    checked(setpgid(0, 0), "create a private process group for kill(0)");
    eq(getpgrp(), getpid(), "sender's private process group");
    block_signal(SIGUSR1);
    SignalReceiver higher(3, SIGUSR1, getpgrp());
    SignalReceiver lower(0, SIGUSR1, getpgrp());
    assign_rank(0, 1);
    eq(kill(0, SIGUSR1), 0, "send to own group");
    eq(take_signal(SIGUSR1), SIGUSR1, "sender also receives the group signal");
    higher.expect_signal(false);
    lower.expect_signal(true);
}

void all_higher_group() {
    SignalReceiver leader(2, SIGUSR1, 0);
    SignalReceiver member(3, SIGUSR1, leader.pid());
    assign_rank(0, 1);
    error(kill(-leader.pid(), SIGUSR1), EPERM, "send to an all-higher group");
    leader.expect_signal(false);
    member.expect_signal(false);
}

void probe_group() {
    SignalReceiver leader(3, SIGUSR1, 0);
    SignalReceiver member(1, SIGUSR1, leader.pid());
    assign_rank(0, 1);
    eq(kill(-leader.pid(), 0), 0, "probe group with one eligible member");
    assign_rank(0, 0);
    error(kill(-leader.pid(), 0), EPERM, "probe group with no eligible member");
    leader.expect_signal(false);
    member.expect_signal(false);
}

void invalid_group_signal() {
    SignalReceiver leader(3, SIGUSR1, 0);
    SignalReceiver member(2, SIGUSR1, leader.pid());
    assign_rank(0, 0);
    error(kill(-leader.pid(), -1), EINVAL, "invalid signal for an all-higher group");
    leader.expect_signal(false);
    member.expect_signal(false);
}

void missing_group() {
    Child leader([](const Peer &) {
        checked(setpgid(0, 0), "create a private process group");
    });
    const pid_t group = leader.pid();
    leader.wait();
    error(kill(-group, SIGUSR1), ESRCH, "signal a reaped one-process group");
}

void linux_uid_permission_remains() {
    SignalReceiver receiver(2, SIGUSR1);
    Child sender([&](const Peer &) {
        assign_rank(0, 2);
        drop_privileges();
        error(kill(receiver.pid(), SIGUSR1), EPERM,
              "different UID with an admissible rank");
    });
    sender.wait();
    receiver.expect_signal(false);
}

void root_can_raise_then_send() {
    SignalReceiver receiver(3, SIGUSR1);
    assign_rank(0, 0);
    error(kill(receiver.pid(), SIGUSR1), EPERM, "root at rank zero sends upward");
    receiver.expect_signal(false);
    assign_rank(0, 3);
    eq(kill(receiver.pid(), SIGUSR1), 0, "root retries at the receiver's rank");
    receiver.expect_signal(true);
}

void zombie_kill_permission() {
    Child child([](const Peer &) { assign_rank(0, 3); });
    const pid_t zombie = child.pid();
    wait_zombie(zombie);
    assign_rank(0, 1);
    error(kill(zombie, SIGUSR1), EPERM, "signal a higher-ranked zombie");
    error(kill(zombie, 0), EPERM, "probe a higher-ranked zombie");
    assign_rank(0, 3);
    eq(kill(zombie, 0), 0, "probe an equal-ranked zombie");
    child.wait();
    error(kill(zombie, 0), ESRCH, "probe a reaped PID");
}

void same_session_sigcont() {
    SignalReceiver receiver(2, SIGCONT);
    Child sender([&](const Peer &peer) {
        assign_rank(0, 0);
        drop_privileges();
        eq(getsid(receiver.pid()), getsid(0), "sender and receiver share a session");
        error(kill(receiver.pid(), SIGCONT), EPERM,
              "same-session SIGCONT to a higher-ranked process");
        peer.notify();
        peer.await();
        eq(kill(receiver.pid(), SIGCONT), 0,
           "same-session SIGCONT across UIDs after ranks match");
    });
    sender.peer().await();
    receiver.expect_signal(false);
    assign_rank(receiver.pid(), 0);
    sender.finish();
    receiver.expect_signal(true);
}

}  // namespace

int main() {
    return run_cases(33, {
        {"kill(-pgid) delivers selectively to a mixed-rank group", mixed_explicit_group},
        {"kill(0) includes the sender and skips higher ranks", own_process_group},
        {"group kill returns EPERM when all members outrank the sender", all_higher_group},
        {"group signal-zero probes apply per-member permission", probe_group},
        {"invalid group signal takes precedence over rank", invalid_group_signal},
        {"group kill reports ESRCH after its last member is reaped", missing_group},
        {"normal Linux UID permissions still apply when ranks match", linux_uid_permission_remains},
        {"root gets a different signal result after raising its own rank", root_can_raise_then_send},
        {"zombies retain their signal permissions until reaped", zombie_kill_permission},
        {"same-session SIGCONT retains the Linux UID exception subject to rank", same_session_sigcont},
    });
}
