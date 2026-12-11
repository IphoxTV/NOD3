# NOD3 General C11 compiler — Unix build (Linux/macOS).
#
#   make            build build_general/nod3c
#   make CC=clang   build with Clang instead of GCC
#   make test       build + run tests/general_regression.py
#   make bench      build + compile and run an example program, timed
#   make clean      remove the binaries produced by this Makefile
#
# Windows/MSVC: use build.bat or CMake. See BUILDING.md.

ifeq ($(origin CC),default)
CC := gcc
endif

CFLAGS ?= -O2
CFLAGS += -std=c11 -Wall -Wextra -Werror -Iinclude
LDLIBS += -lm
PYTHON ?= python3

BIN := build_general/nod3c
EXAMPLE := examples/general/mod_main.n3

.PHONY: all test bench clean

all: $(BIN)

$(BIN): src/nod3c.c $(wildcard src/*.h) $(wildcard include/*.h)
	mkdir -p build_general
	$(CC) $(CFLAGS) src/nod3c.c $(LDLIBS) -o $(BIN)

test: $(BIN)
	$(PYTHON) tests/general_regression.py

bench: $(BIN)
	$(BIN) --general $(EXAMPLE) build_general/nod3_program.c
	$(CC) $(CFLAGS) build_general/nod3_program.c $(LDLIBS) -o build_general/nod3_program
	bash -c 'time ./build_general/nod3_program'

clean:
	rm -f $(BIN) build_general/nod3_program build_general/nod3_program.c
