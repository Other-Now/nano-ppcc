CC      ?= gcc
CFLAGS  ?= -O2 -Wall -Wextra -std=c99
SRC     = src/ppcc.c
OBJ     = $(SRC:.c=.o)
BIN     = ppcc

.PHONY: all clean run test test-host

all: $(BIN)

$(BIN): $(SRC) src/ppcc.h
	$(CC) $(CFLAGS) -o $@ $(SRC)

run: $(BIN)
	./$(BIN) tests/demo.pp --dump

# Host-side semantic validation: interpret the IR and compare main's return
# value against the expected value. Needs no ppc64le toolchain.
test-host: $(BIN)
	@scripts/run_tests.sh host

# Full pipeline: assemble + link + run under qemu-ppc64le. Needs a ppc64le
# cross toolchain (ppc64le-linux-gnu-gcc/as/ld) and qemu-ppc64le.
test: $(BIN)
	@scripts/run_tests.sh qemu

clean:
	rm -f $(BIN) $(OBJ) tests/*.s tests/*.out
