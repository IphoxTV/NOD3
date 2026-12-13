# NOD3 General C11 compiler — Unix build (Linux/macOS).
#
#   make            build build_general/nod3c
#   make CC=clang   build with Clang instead of GCC
#   make test       build + run tests/general_regression.py
#   make bench      build + compile and run an example program, timed
#   make install PREFIX=<dir>   self-contained layout (see INSTALL.md);
#                               DESTDIR=<stage> supported for packaging
#   make uninstall PREFIX=<dir> remove what install put there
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

# ---- Install: self-contained, relocatable prefix (INSTALL.md) ----
# Same layout as CMake's install rules; keep the two in sync
# (tests/install_layout.py installs both ways and compares trees).
# std/ and include/ stay siblings of bin/ so std/... imports resolve
# exe-relative (<exe>/../std) and the generated C finds its runtime
# header with -I<prefix>/include. No absolute paths are baked in:
# the prefix can be moved after install. Install into a clean
# prefix (or uninstall first): copying over an old install does not
# delete files that a newer version dropped.
PREFIX ?= /usr/local
DESTDIR ?=
INSTALL ?= install
DEST := $(DESTDIR)$(PREFIX)

.PHONY: install uninstall

install: $(BIN)
	$(INSTALL) -d $(DEST)/bin $(DEST)/std $(DEST)/include $(DEST)/tools \
		$(DEST)/examples $(DEST)/demo $(DEST)/docs $(DEST)/grammar
	$(INSTALL) -m 0755 $(BIN) $(DEST)/bin/nod3c
	printf '%s\n' '#!/usr/bin/env python3' \
		'"""nod3 launcher (installed layout): forwards to ../tools/nod3.py.' \
		'Resolves symlinks, so linking this file onto PATH keeps working.' \
		'Needs Python 3; bin/nod3c alone needs none. See INSTALL.md."""' \
		'import os' 'import sys' 'from pathlib import Path' '' \
		'root = Path(__file__).resolve().parent.parent' \
		'os.execv(sys.executable,' \
		'         [sys.executable, str(root / "tools" / "nod3.py"), *sys.argv[1:]])' \
		> $(DEST)/bin/nod3
	chmod 0755 $(DEST)/bin/nod3
	$(INSTALL) -m 0644 std/*.n3 std/README.md $(DEST)/std/
	$(INSTALL) -m 0644 include/*.h $(DEST)/include/
	$(INSTALL) -m 0644 tools/*.py tools/*.n3 $(DEST)/tools/
	$(INSTALL) -m 0644 README.md INSTALL.md BUILDING.md LLM_SPEC.md \
		LLM_SPEC_CORE.md PACKAGES.md GENERAL_LANGUAGE.md $(DEST)/
	cp -R examples/general $(DEST)/examples/
	cp -R demo/logvault $(DEST)/demo/
	cp -R docs/. $(DEST)/docs/
	$(INSTALL) -m 0644 grammar/*.gbnf $(DEST)/grammar/
	rm -rf $(DEST)/demo/logvault/__pycache__ \
		$(DEST)/demo/logvault/bench-results.json \
		$(DEST)/examples/general/__pycache__
	@echo "installed NOD3 to $(DEST) (add $(PREFIX)/bin to PATH; see INSTALL.md)"

# Removes exactly the entries install creates (plus the program
# cache under build_general/ that tools/nod3.py may have written
# into a writable prefix). Refuses empty or root PREFIX.
uninstall:
	@test -n "$(PREFIX)" && test "$(PREFIX)" != "/" || \
		{ echo "uninstall: refusing PREFIX='$(PREFIX)'"; exit 1; }
	rm -f $(DEST)/bin/nod3c $(DEST)/bin/nod3 \
		$(DEST)/README.md $(DEST)/INSTALL.md $(DEST)/BUILDING.md \
		$(DEST)/LLM_SPEC.md $(DEST)/LLM_SPEC_CORE.md \
		$(DEST)/PACKAGES.md $(DEST)/GENERAL_LANGUAGE.md
	rm -rf $(DEST)/std $(DEST)/include $(DEST)/tools \
		$(DEST)/examples/general $(DEST)/demo/logvault \
		$(DEST)/docs $(DEST)/grammar $(DEST)/build_general
	-rmdir $(DEST)/examples $(DEST)/demo $(DEST)/bin 2>/dev/null
	@echo "uninstalled NOD3 from $(DEST)"
