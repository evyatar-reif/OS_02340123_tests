TESTS := $(sort $(wildcard test*.cpp))
SOURCES := $(filter-out $(TESTS),$(wildcard *.cpp))
HEADERS := $(wildcard *.h)
TARGETS := $(TESTS:.cpp=.out)
RESULTS := $(TESTS:.cpp=.log)
GRADE := grade.txt
CXXFLAGS := -std=c++11 -O3

# Tests that must run as a regular user, as their .log names (e.g. mytest.log).
# Tests that need root should run with `sudo make test`: the tests listed here
# then drop back to the user who called sudo. Without sudo, everything runs as
# the current user. test2 needs root, so run the tests with `sudo make test`.
NONROOT_RESULTS :=
RUN_AS = $(if $(and $(filter $@,$(NONROOT_RESULTS)),$(SUDO_USER)),sudo -u $(SUDO_USER),)

.PHONY: all test clean handin
all: $(TARGETS)

$(TARGETS): %.out: %.cpp $(SOURCES) $(HEADERS)
	$(CXX) $(CXXFLAGS) $< $(SOURCES) -o $@

test: $(GRADE)

$(GRADE): $(RESULTS)
	grep SUCCESS $^ | wc -l > $@

$(RESULTS): %.log: %.out
	-timeout --foreground 60 taskset -c 0 $(RUN_AS) ./$< > $@ 2>&1

clean:
	rm -f $(TARGETS) $(RESULTS) $(GRADE)

# Packs the submission. Run it in a folder that holds only the kernel files you
# changed (in their kernel directory structure), submitters.txt and this makefile.
# Every directory in the folder is packed, so include every kernel file you changed.

# Every submission has these files (see section 6 of the assignment).
REQUIRED_FILES := \
	kernel/hw2.c \
	kernel/Makefile \
	include/linux/syscalls.h \
	arch/x86/entry/syscalls/syscall_64.tbl

handin:
	@echo "HANDIN"
	@if ! grep -q 'VERSION_ID="18.04"' /etc/os-release; then \
		echo "WARNING: this is not the course VM (Ubuntu 18.04). Make sure every kernel file you"; \
		echo "WARNING: pack comes from the course VM's kernel source (4.15), or it may not build."; \
	fi
	@for dir in certs crypto debian; do \
		if [ -d "./$$dir" ]; then \
			echo "You are trying to pack the entire kernel source code - copy only the files you modified into a folder with this makefile and try again."; exit 1; \
		fi; \
	done
	@if [ ! -f "./submitters.txt" ]; then \
		echo "submitters.txt not found"; exit 1; \
	fi
	@for f in $(REQUIRED_FILES); do \
		if [ ! -f "./$$f" ]; then \
			echo "$$f not found - are you in the right directory?"; exit 1; \
		fi; \
	done
	rm -f final.zip
	zip -r final.zip submitters.txt $$(ls -d */)
	@echo "Packed final.zip with these files - check that every kernel file you changed is listed:"
	@unzip -Z1 final.zip | grep -v '/$$'
	@echo "OK"
