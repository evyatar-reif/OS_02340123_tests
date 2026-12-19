#include "extra_test.h"

using namespace extra;

namespace {

void nearest_after_self_raise() {
    assign_rank(0, 3);
    const pid_t grandparent = getpid();
    Child parent([&](const Peer &) {
        assign_rank(0, 2);
        Child subject([&](const Peer &) {
            assign_rank(0, 1);
            eq(get_nearest_superior(), getppid(), "nearest before self-raise");
            assign_rank(0, 2);
            eq(get_nearest_superior(), grandparent, "nearest after self-raise");
        });
        subject.wait();
    });
    parent.wait();
}

void nearest_after_parent_raise() {
    assign_rank(0, 3);
    const pid_t grandparent = getpid();
    Child parent([&](const Peer &) {
        assign_rank(0, 1);
        Child subject([&](const Peer &peer) {
            assign_rank(0, 1);
            eq(get_nearest_superior(), grandparent, "nearest with equal-ranked parent");
            peer.notify();
            peer.await();
            eq(get_rank(0), 1, "subject's rank is unchanged");
            eq(get_nearest_superior(), getppid(), "nearest after parent raises its rank");
        });
        subject.peer().await();
        assign_rank(0, 2);
        subject.finish();
    });
    parent.wait();
}

void nearest_ignores_nonancestors() {
    assign_rank(0, 2);
    const pid_t grandparent = getpid();
    Child parent([&](const Peer &) {
        assign_rank(0, 1);
        Child sibling([](const Peer &peer) {
            assign_rank(0, 3);
            peer.notify();
            peer.await();
        });
        sibling.peer().await();
        Child subject([&](const Peer &) {
            assign_rank(0, 1);
            Child descendant([](const Peer &peer) {
                assign_rank(0, 3);
                peer.notify();
                peer.await();
            });
            descendant.peer().await();
            eq(get_nearest_superior(), grandparent, "nearest with higher non-ancestors");
            descendant.finish();
        });
        subject.wait();
        sibling.finish();
    });
    parent.wait();
}

void nearest_after_adoption() {
    assign_rank(0, 3);
    with_adopted_child(
        [](pid_t, pid_t) {},
        [](pid_t, pid_t) {},
        [](pid_t parent) {
            eq(get_nearest_superior(), parent, "nearest is the current direct parent");
        });
}

void nonroot_sets_adopted_child() {
    assign_rank(0, 2);
    drop_privileges();
    with_adopted_child(
        [](pid_t, pid_t grandchild) {
            error(set_rank(grandchild, 2), EPERM, "change before becoming a direct parent");
            eq(get_rank(grandchild), 1, "child's rank before adoption");
        },
        [](pid_t, pid_t child) {
            eq(set_rank(child, 2), 0, "raise a newly adopted direct child");
            eq(get_rank(child), 2, "adopted child's new rank");
        },
        [](pid_t) {});
}

void nearest_through_deep_plateau() {
    assign_rank(0, 3);
    const pid_t superior = getpid();
    Child first([&](const Peer &peer) {
        hold_chain(peer, 1, 32, [](int) { return 1; }, [&] {
            eq(get_nearest_superior(), superior, "nearest beyond 31 equal ancestors");
        });
    });
    expect(first.peer().receive() > 1, "expected a live leaf PID");
    first.finish();
}

void nearest_after_exec() {
    assign_rank(0, 2);
    const std::string parent = std::to_string(getpid());
    Child subject([&](const Peer &) {
        assign_rank(0, 1);
        execl("/proc/self/exe", "test8.out", "--check-exec-superior", parent.c_str(),
              static_cast<char *>(nullptr));
        checked(-1, "exec nearest-superior probe");
    });
    subject.wait();
}

}  // namespace

int main(int argc, char **argv) {
    if (argc == 3 && std::strcmp(argv[1], "--check-exec-superior") == 0) {
        try {
            eq(get_nearest_superior(), std::stol(argv[2]), "nearest superior after exec");
            return 0;
        } catch (const std::exception &failure) {
            std::cerr << "  " << failure.what() << std::endl;
            return 1;
        }
    }
    return run_cases(26, {
        {"nearest superior moves farther away when the caller raises its rank", nearest_after_self_raise},
        {"nearest superior moves to the parent when the parent raises its rank", nearest_after_parent_raise},
        {"nearest superior ignores higher-ranked siblings and descendants", nearest_ignores_nonancestors},
        {"nearest superior follows the new parent after adoption", nearest_after_adoption},
        {"direct-child permissions apply after adoption", nonroot_sets_adopted_child},
        {"nearest superior searches past 31 equal-ranked ancestors", nearest_through_deep_plateau},
        {"nearest superior resolves the current parent after exec", nearest_after_exec},
    });
}
