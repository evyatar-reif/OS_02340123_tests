# HW2 additional test cases

## Stress-test design

The 50 cases exercise the five assignment syscalls and the rank rule for user-generated signals. Each case runs in its own process. The process fixtures synchronize rank changes, signal checks, and exits over sockets. A held zombie is observed with `waitid(WNOWAIT)`, and a test-owned subreaper makes adoption deterministic. Signal receivers block the signal and check for pending delivery after the sending syscall returns. The process-group cases create private groups. The wide and deep trees use fixed sizes and ranks so every expected count is reproducible.

## Running the tests

Use the course Ubuntu 18.04 VM with your modified HW2 kernel compiled and booted. The tests require `g++` with C++11 support, GNU Make, and `sudo`. They use the assignment's system call numbers 333 through 337.

Clone the repository in the VM, then build and run the five additional executables.

```sh
git clone https://github.com/evyatar-reif/OS_02340123_tests.git
cd OS_02340123_tests/HW2/tests
make
sudo make test
cat grade.txt
```

If you already cloned the repository, enter `HW2/tests` within your clone. The original makefile automatically discovers all `test*.cpp` files, builds the executables, and records their output in `test6.log` through `test10.log`. The expected `grade.txt` is `5` when all 50 cases pass.

The makefile reuses logs for unchanged executables. To run every test again after rebuilding or rebooting your kernel, use `sudo make clean` followed by `sudo make test`.

To build and run an individual test from the same directory, use the following commands.

```sh
make test6.out
sudo ./test6.out
```

The executables use root for setup and explicitly drop all user and group privileges in the non-root scenarios. C01 reads newly appended records from `/dev/kmsg`, which requires permission to read the kernel log. C17 and C32 re-exec their test binary through `/proc/self/exe`.

Each executable prints a pass or fail line for each case ID and prints `SUCCESS` when all its cases pass. See the corresponding log for failed checks and their expected values.

Error names below refer to user-space observations. The syscall or wrapper returns `-1` and sets `errno` to the named value.

## test6.cpp — hello and rank access

| Case | Exercise | Expected result |
| --- | --- | --- |
| C01 | Move a kernel log reader to the tail, then invoke `hello()`. | Returns 0. A newly appended record has the message `Hello, World!`. |
| C02 | Call `hello()` 32 times as an unprivileged process at rank 0. | Every call returns 0. The caller's rank stays 0. |
| C03 | Call `set_rank()` with a negative PID and valid rank. | `EINVAL`. |
| C04 | Ask `set_rank()` to assign -1 and 4 to a rank-2 caller. | Both calls return `EINVAL`. The rank stays 2 after each call. |
| C05 | Call `set_rank()` with rank 4 and a reaped PID. | `EINVAL` takes precedence over `ESRCH`. |
| C06 | Call `set_rank()` with rank 1 and a reaped PID. | `ESRCH`. |
| C07 | Call `get_rank()` with a negative PID. | `EINVAL`. |
| C08 | Read the rank of a root-owned parent from a non-root, rank-0 child. | `get_rank()` returns the parent's rank, 2. |
| C09 | Read the rank of a rank-1 zombie, then reap it and query again. | Returns 1 before reaping and `ESRCH` afterward. |
| C10 | As non-root at rank 2, lower self to 1 by PID, set rank 1 again via PID 0, then try to raise self to 2. | Lowering and retaining the rank succeed. The raise returns `EPERM`, and the final rank is 1. |
| C11 | A non-root parent at rank 2 raises its rank-0 direct child to 2. | Returns 0. Both parent and child read their own rank as 2. |
| C12 | A non-root parent at rank 2 tries to raise its rank-1 direct child to 3. | `EPERM`. The child's rank stays 1. |
| C13 | A non-root parent at rank 1 tries to demote its rank-3 direct child to 0. | `EPERM`. The child's rank stays 3. |
| C14 | A non-root process at rank 2 tries to change its rank-1 grandchild to 0. | `EPERM`. The grandchild's rank stays 1. |
| C15 | A root process at rank 0 sets its rank-2 parent to 3. | Returns 0. The parent becomes rank 3, and the caller remains rank 0. |

## test7.cpp — inheritance and subtree counting

| Case | Exercise | Expected result |
| --- | --- | --- |
| C16 | Fork at rank 2, change the parent to 1, fork again, then change the older child to 0. | The older child retains 2 until its own change. The younger child inherits 1. The parent and younger child stay at 1 when the older child becomes 0. |
| C17 | Execute a new image as an unprivileged process at rank 1. | The PID and effective UID stay the same, and `get_rank(0)` still returns 1. |
| C18 | Count with a negative PID and threshold 0. | `EINVAL`. |
| C19 | Count an existing process with thresholds -1 and 4. | Both calls return `EINVAL`. |
| C20 | Count with threshold 4 and a reaped PID. | `EINVAL` takes precedence over `ESRCH`. |
| C21 | Count through a rank-0 root and rank-1 intermediary to a rank-3 leaf. | The root at threshold 2, intermediary at threshold 3, and leaf at threshold 3 each return 1. |
| C22 | Count a root-owned sibling branch from a non-root, rank-0 caller. The branch contains two rank-2 processes. | Thresholds 2 and 3 return 2 and 0, respectively. |
| C23 | Count a rank-0 root and 24 direct children evenly spread across ranks. Raise the six rank-0 children to 3 and repeat the queries eight times. | Thresholds 0 through 3 yield `25, 18, 12, 6` before the updates and `25, 24, 18, 12` afterward. |
| C24 | Count a rank-0 root with 32 generations underneath it, with rank cycling by depth. | Thresholds 0 through 3 yield `33, 24, 16, 8`. The leaf at threshold 0 returns 1. |
| C25 | Count while a grandchild is adopted by the case's subreaper and the former parent is held as a zombie. | The subreaper's threshold-0 count changes from 3 to 2. The former parent's count changes from 2 to 0. The adopted child's threshold-1 count is 1. |

## test8.cpp — nearest superior and adoption

| Case | Exercise | Expected result |
| --- | --- | --- |
| C26 | Raise a rank-1 caller to 2 below a rank-2 parent and rank-3 grandparent. | The answer changes from the parent PID to the grandparent PID. |
| C27 | Raise the parent of a rank-1 caller from rank 1 to 2, with a rank-3 grandparent above them. | The answer changes from the grandparent PID to the parent PID. The caller's rank stays 1. |
| C28 | Give a rank-1 caller a rank-3 sibling and child, a rank-1 parent, and a rank-2 grandparent. | Returns the rank-2 grandparent's PID. |
| C29 | Adopt a rank-1 orphan into a rank-3 subreaper after its rank-2 parent exits. | The nearest superior changes from the original parent PID to the subreaper PID. |
| C30 | Have a rank-2 non-root subreaper attempt to raise a rank-1 grandchild before and after adopting it. | Before adoption the call returns `EPERM` and rank stays 1. After adoption it returns 0 and the rank becomes 2. |
| C31 | Query from the leaf of a 32-generation chain where every descendant is rank 1 and the root is rank 3. | The search passes 31 equal-ranked ancestors and returns the root PID. |
| C32 | Re-exec a rank-1 process beneath a rank-2 parent and query the superior from the new image. | Returns the same parent PID supplied to the new image. |

## test9.cpp — kill permissions

| Case | Exercise | Expected result |
| --- | --- | --- |
| C33 | Send `SIGUSR1` to an explicit private process group with ranks 3, 1, and 0 from an outside rank-1 sender. | Returns 0. Ranks 1 and 0 receive the signal. Rank 3 does not. |
| C34 | Send `kill(0, SIGUSR1)` from rank 1 in a private group shared with ranks 3 and 0. | Returns 0. The sender and rank-0 member receive the signal. Rank 3 does not. |
| C35 | Send a signal to a group consisting only of processes above the caller's rank. | `EPERM`. Neither member receives `SIGUSR1`. |
| C36 | Probe a group with signal 0, first when one member matches the caller's rank and then when both outrank the caller. | Returns 0 for the mixed group and `EPERM` when every member is higher. No signal is delivered. |
| C37 | Send signal -1 to a group consisting only of higher-ranked processes. | `EINVAL` takes precedence over the rank rejection. Neither member receives `SIGUSR1`. |
| C38 | Send to a private group after its sole member has been reaped. | `ESRCH`. |
| C39 | A non-root rank-2 process sends `SIGUSR1` to a root-owned rank-2 process. | `EPERM` under ordinary Linux UID checks. The target receives no signal. |
| C40 | Root at rank 0 signals a rank-3 receiver, raises itself to 3, and retries. | The first send returns `EPERM` with no delivery. The retry returns 0 and delivers `SIGUSR1`. |
| C41 | Signal and probe a higher-ranked zombie. Raise the sender to the zombie's rank, probe again, then reap the zombie and retry. | Both upward calls return `EPERM`. The equal-ranked probe returns 0. The probe after reaping returns `ESRCH`. |
| C42 | A non-root rank-0 sender sends `SIGCONT` to a root-owned receiver in the same session, first at rank 2 and then at rank 0. | The first call returns `EPERM` with no delivery. The second returns 0 and delivers `SIGCONT` through Linux's same-session permission rule. |

## test10.cpp — alternate signal paths

| Case | Exercise | Expected result |
| --- | --- | --- |
| C43 | Invoke `tkill()` with both `SIGUSR1` and signal 0 against a higher rank. | Both calls return `EPERM`. No signal arrives. |
| C44 | Invoke `tkill()` with `SIGUSR1` against a lower rank. | Returns 0 and delivers `SIGUSR1`. |
| C45 | Invoke `tgkill()` with a valid TGID and TID for a higher-ranked receiver, first with signal -1 and then with `SIGUSR1`. | Returns `EINVAL` for the invalid signal and `EPERM` for the valid signal. No signal arrives. |
| C46 | Invoke `tgkill()` with the wrong TGID for a higher-ranked TID, then match ranks and retry with the correct TGID. | The mismatched call returns `ESRCH` with no delivery. The corrected call returns 0 and delivers `SIGUSR1`. |
| C47 | Send a real-time signal with `sigqueue()` and a payload to a higher rank. | `EPERM`. No signal is queued. |
| C48 | Queue two real-time signals of the same number, with payloads 15 and 27, to a lower-ranked process. | Both sends return 0. The receiver reads 15 then 27, each tagged `SI_QUEUE` with the sender's PID and UID. No extra record is pending. |
| C49 | Let a rank-1 child exit normally while its rank-3 parent waits for `SIGCHLD`. | The parent receives kernel-generated `SIGCHLD` with `CLD_EXITED`, the child's PID, and exit status 0. |
| C50 | Use `sigqueue()` with signal 0 against a higher-ranked receiver, then against the same receiver at a matching rank. | The first probe returns `EPERM`. The second returns 0. No real-time signal is queued. |
