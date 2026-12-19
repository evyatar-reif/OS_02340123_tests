#include "utils.h"

long set_rank(pid_t pid, int rank)                { return syscall(334, pid, rank); }
long get_rank(pid_t pid)                          { return syscall(335, pid); }
long count_subtree_rank(pid_t pid, int min_rank)  { return syscall(336, pid, min_rank); }
long get_nearest_superior(void)                   { return syscall(337); }


int fork_with_channel(Channel &channel) {
	int pipe_to_parent[2] = {};
	int pipe_to_child[2] = {};

	if (pipe(pipe_to_parent) != 0 || pipe(pipe_to_child) != 0) {
		return -1;
	}

	int pid = fork();
	if (pid == 0) {
		// child
		close(pipe_to_parent[0]);
		close(pipe_to_child[1]);
		channel.read_end = pipe_to_child[0];
		channel.write_end = pipe_to_parent[1];
	} else {
		// parent
		close(pipe_to_child[0]);
		close(pipe_to_parent[1]);
		channel.read_end = pipe_to_parent[0];
		channel.write_end = pipe_to_child[1];
	}
	return pid;
}


void sync_with(Channel &channel) {
	char buf[1] = {};
	if (write(channel.write_end, buf, 1) != 1 || read(channel.read_end, buf, 1) < 0) {
		std::cout << "sync_with failed" << std::endl;
	}
}


pid_t dead_pid() {
	pid_t pid = fork();
	if (pid == 0) {
		_exit(0);
	}
	waitpid(pid, NULL, 0);
	return pid;
}


bool wait_for_signal(const volatile sig_atomic_t &counter, int base) {
	for (int i = 0; i < 3000 && counter <= base; i++) {
		usleep(1000);
	}
	return counter > base;
}


void check(int grade_pipe[2], bool success) {
	char buf[1] = { (char)success };
	if (write(grade_pipe[1], buf, 1) != 1) {
		std::cout << "grade pipe write failed" << std::endl;
	}
}


void check_eq(int grade_pipe[2], const char *label, long actual, long expected) {
	std::cout << label << ": got " << actual << ", expected " << expected << std::endl;
	check(grade_pipe, actual == expected);
}


void check_err(int grade_pipe[2], const char *label, long actual, int expected_errno) {
	int actual_errno = errno;
	std::cout << label << ": got " << actual << " (errno " << actual_errno
	          << "), expected -1 (errno " << expected_errno << ")" << std::endl;
	check(grade_pipe, actual == -1 && actual_errno == expected_errno);
}


void wait_ok(int grade_pipe[2], pid_t pid) {
	int status = 0;
	pid_t r = waitpid(pid, &status, 0);
	std::cout << "child " << pid << " status " << status << std::endl;
	check(grade_pipe, r == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
}


void evaluate(int grade_pipe[2]) {
	char buf[1] = {};
	int successes = 0;
	int checks = 0;
	close(grade_pipe[1]);

	while (read(grade_pipe[0], buf, 1) > 0) {
		checks += 1;
		successes += (int)buf[0];
	}
	close(grade_pipe[0]);

	std::cout << successes << " out of " << checks << " checks passed" << std::endl;
	if (checks > 0 && successes == checks) {
		std::cout << "===== SUCCESS =====" << std::endl;
	} else if (checks == 0) {
		std::cout << "===== FAIL: no checks were recorded =====" << std::endl;
	} else {
		std::cout << "===== FAIL: " << checks - successes << " of " << checks
		          << " checks failed =====" << std::endl;
	}
}
