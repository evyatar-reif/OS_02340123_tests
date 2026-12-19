# OS 02340123 tests

Additional tests for the Technion Operating Systems course. Each homework has its own test suite and usage instructions.

| Homework | Tests | Usage |
| --- | --- | --- |
| HW1 | 110 `smash` cases and 2 optional cases | [HW1 README](HW1/README.md) |
| HW2 | 50 additional kernel syscall and signal-permission cases | [HW2 README](HW2/tests/README.md) |

Run the tests in the course Linux VM. From the root of this repository, use the following commands.

**HW1**

```sh
cd HW1
python3 test_suite.py run
```

**HW2** (after booting your HW2 kernel)

```sh
cd HW2/tests
make
sudo make test
```
