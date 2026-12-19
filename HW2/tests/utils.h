#ifndef HW2_UTILS_H_
#define HW2_UTILS_H_

#include <sys/types.h>
#include <sys/wait.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <signal.h>
#include <stdlib.h>
#include <errno.h>
#include <iostream>

// The value our system calls return on success. Linux has no named constant
// for it (EXIT_SUCCESS is for exit statuses), so we define one.
const long SYSCALL_SUCCESS = 0;

// System call wrappers
long set_rank(pid_t pid, int rank);
long get_rank(pid_t pid);
long count_subtree_rank(pid_t pid, int min_rank);
long get_nearest_superior(void);

// A two-way connection between a parent and one child, made of two pipes.
// Each process holds its own Channel, pointing at the other process.
// It is used to control the order in which the two processes run.
struct Channel {
	int read_end = -1;   // receives bytes from the other process
	int write_end = -1;  // sends bytes to the other process
};

// Like fork(), and also connects the parent and the child with `channel`.
// Returns what fork() returns: 0 in the child, the child's pid in the parent.
int fork_with_channel(Channel &channel);

// Waits until the process on the other end of `channel` also calls sync_with().
// Neither process continues until both have reached this point, so code that
// comes after a sync_with() in one process runs after the code that comes
// before the matching sync_with() in the other.
//
// In the tests, every sync_with() call is labelled
// "<channel> #n (meets line L): ...". The n-th sync_with() on a channel in one
// process meets the n-th sync_with() on the same channel in the other process,
// so the two calls that meet carry the same "<channel> #n", and L is the line of
// the other call.
void sync_with(Channel &channel);

// returns the pid of a process that has already exited and been reaped
pid_t dead_pid();

// waits (up to a few seconds) until `counter` rises above `base`
bool wait_for_signal(const volatile sig_atomic_t &counter, int base);

// record one check in the test's total
void check(int grade_pipe[2], bool success);

// record that `actual` equals `expected`
void check_eq(int grade_pipe[2], const char *label, long actual, long expected);

// record that a wrapper returned -1 with this errno; call it right after the syscall
void check_err(int grade_pipe[2], const char *label, long actual, int expected_errno);

// wait for a child and record that it exited normally with status 0
void wait_ok(int grade_pipe[2], pid_t pid);

// count all the checks, and print SUCCESS only if there were some and all passed.
// Every process that holds the pipe must exit before this returns.
void evaluate(int grade_pipe[2]);

#endif // HW2_UTILS_H_
