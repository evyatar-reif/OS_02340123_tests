#include "extra_test.h"

#include <memory>
#include <vector>

using namespace extra;

namespace {

void fork_snapshot() {
    assign_rank(0, 2);
    Child older([](const Peer &peer) {
        peer.notify();
        peer.await();
        eq(get_rank(0), 2, "first child retains the earlier rank");
        assign_rank(0, 0);
        peer.notify();
        peer.await();
    });
    older.peer().await();

    assign_rank(0, 1);
    Child younger([](const Peer &peer) {
        eq(get_rank(0), 1, "second child inherits the new rank");
        peer.notify();
        peer.await();
        eq(get_rank(0), 1, "second child's rank after its sibling's change");
    });
    younger.peer().await();
    older.peer().notify();
    older.peer().await();
    eq(get_rank(older.pid()), 0, "first child's independent rank");
    eq(get_rank(0), 1, "parent's rank after the first child's change");
    older.finish();
    younger.finish();
}

// Re-exec this binary in a mode that does not start the test suite again.
void exec_rank() {
    assign_rank(0, 2);
    Child child([](const Peer &) {
        drop_privileges();
        assign_rank(0, 1);
        const std::string pid = std::to_string(getpid());
        execl("/proc/self/exe", "test7.out", "--check-exec-rank", pid.c_str(),
              static_cast<char *>(nullptr));
        checked(-1, "exec non-root rank probe");
    });
    child.wait();
}

void count_negative_pid() {
    error(count_subtree_rank(-getpid(), 0), EINVAL, "count with negative PID");
}

void count_out_of_range() {
    error(count_subtree_rank(0, -1), EINVAL, "count with negative threshold");
    error(count_subtree_rank(getpid(), 4), EINVAL, "count with threshold above three");
}

void count_invalid_before_lookup() {
    error(count_subtree_rank(missing_pid(), 4), EINVAL,
          "count with invalid threshold and reaped PID");
}

void count_through_low_ranks() {
    assign_rank(0, 0);
    Child middle([](const Peer &parent) {
        assign_rank(0, 1);
        Child leaf([](const Peer &peer) {
            assign_rank(0, 3);
            peer.notify();
            peer.await();
        });
        leaf.peer().await();
        parent.send(leaf.pid());
        parent.await();
        leaf.finish();
    });
    const pid_t leaf = middle.peer().receive();
    eq(count_subtree_rank(0, 2), 1, "count from below the threshold");
    eq(count_subtree_rank(middle.pid(), 3), 1, "count through a low-ranked parent");
    eq(count_subtree_rank(leaf, 3), 1, "count includes the qualifying leaf");
    middle.finish();
}

void count_across_users() {
    Child branch([](const Peer &parent) {
        assign_rank(0, 2);
        Child leaf([](const Peer &peer) {
            peer.notify();
            peer.await();
        });
        leaf.peer().await();
        parent.notify();
        parent.await();
        leaf.finish();
    });
    branch.peer().await();
    Child reader([&](const Peer &) {
        drop_privileges();
        assign_rank(0, 0);
        eq(count_subtree_rank(branch.pid(), 2), 2, "count another user's branch");
        eq(count_subtree_rank(branch.pid(), 3), 0, "high threshold in another branch");
    });
    reader.wait();
    branch.finish();
}

void count_wide_tree() {
    const int width = 24;
    assign_rank(0, 0);
    std::vector<std::unique_ptr<Child>> children;
    for (int i = 0; i < width; ++i) {
        children.emplace_back(new Child([i](const Peer &peer) {
            assign_rank(0, i % 4);
            peer.notify();
            peer.await();
        }));
        children.back()->peer().await();
    }
    const int before[] = {25, 18, 12, 6};
    for (int min_rank = 0; min_rank <= 3; ++min_rank) {
        eq(count_subtree_rank(0, min_rank), before[min_rank], "wide tree before updates");
    }

    for (int i = 0; i < width; i += 4) {
        assign_rank(children[i]->pid(), 3);
    }
    const int after[] = {25, 24, 18, 12};
    for (int repetition = 0; repetition < 8; ++repetition) {
        for (int min_rank = 0; min_rank <= 3; ++min_rank) {
            eq(count_subtree_rank(0, min_rank), after[min_rank], "wide tree after updates");
        }
    }
    for (auto &child : children) {
        child->finish();
    }
}

void count_deep_tree() {
    assign_rank(0, 0);
    Child first([](const Peer &peer) {
        hold_chain(peer, 1, 32, [](int depth) { return depth % 4; }, [] {});
    });
    const pid_t leaf = first.peer().receive();
    const int expected[] = {33, 24, 16, 8};
    for (int min_rank = 0; min_rank <= 3; ++min_rank) {
        eq(count_subtree_rank(0, min_rank), expected[min_rank], "32-generation tree");
    }
    eq(count_subtree_rank(leaf, 0), 1, "last leaf's subtree size");
    first.finish();
}

void count_after_adoption() {
    assign_rank(0, 3);
    with_adopted_child(
        [](pid_t former_parent, pid_t) {
            eq(count_subtree_rank(0, 0), 3, "subtree before adoption");
            eq(count_subtree_rank(former_parent, 0), 2, "old parent's live subtree");
        },
        [](pid_t former_parent, pid_t orphan) {
            eq(count_subtree_rank(0, 0), 2, "subtree after adoption");
            eq(count_subtree_rank(former_parent, 0), 0, "old parent's zombie subtree");
            eq(count_subtree_rank(orphan, 1), 1, "adopted child remains alive");
        },
        [](pid_t) {});
}

}  // namespace

int main(int argc, char **argv) {
    if (argc == 3 && std::strcmp(argv[1], "--check-exec-rank") == 0) {
        try {
            eq(getpid(), std::stol(argv[2]), "PID after exec");
            eq(geteuid(), regular_uid, "effective UID after exec");
            eq(get_rank(0), 1, "rank after exec");
            return 0;
        } catch (const std::exception &failure) {
            std::cerr << "  " << failure.what() << std::endl;
            return 1;
        }
    }
    return run_cases(16, {
        {"fork snapshots the parent's rank independently for each child", fork_snapshot},
        {"non-root exec preserves a non-default rank", exec_rank},
        {"count_subtree_rank rejects a negative PID", count_negative_pid},
        {"count_subtree_rank rejects both invalid threshold bounds", count_out_of_range},
        {"count_subtree_rank validates threshold before PID lookup", count_invalid_before_lookup},
        {"subtree traversal reaches qualifying descendants through low ranks", count_through_low_ranks},
        {"non-root can count a sibling branch owned by root", count_across_users},
        {"wide subtree counts reflect live rank changes", count_wide_tree},
        {"subtree counting traverses 32 generations", count_deep_tree},
        {"subtree counting follows reparenting", count_after_adoption},
    });
}
