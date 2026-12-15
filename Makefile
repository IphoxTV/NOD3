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
# Same layout as CMake's install rules, build.bat and
# tools/nod3_release.py; keep them in sync (tests/install_layout.py
# installs every way and compares trees):
#   $(PREFIX)/bin/nod3, bin/nod3c   launchers (symlink-safe)
#   $(PREFIX)/lib/nod3/bin/nod3c    the real compiler; std imports
#                                   resolve exe-relative (../std)
#   $(PREFIX)/lib/nod3/{std,include,tools,spec,demo,examples,docs,
#                       grammar}/
#   $(PREFIX)/README.md INSTALL.md BUILDING.md docs/PACKAGES.md
#             docs/GENERAL_LANGUAGE.md LICENSE NOTICE
# No absolute paths are baked in: the prefix can be moved after
# install. Paths are quoted so a PREFIX containing spaces works.
# Install into a clean prefix (or uninstall first): copying over an
# old install does not delete files that a newer version dropped.
PREFIX ?= /usr/local
DESTDIR ?=
INSTALL ?= install
DEST := $(DESTDIR)$(PREFIX)
LIBDIR := $(DEST)/lib/nod3

.PHONY: install uninstall

install: $(BIN)
	$(INSTALL) -d "$(DEST)/bin" "$(LIBDIR)/bin" "$(LIBDIR)/std" \
		"$(LIBDIR)/include" "$(LIBDIR)/tools" "$(LIBDIR)/spec" \
		"$(LIBDIR)/examples" "$(LIBDIR)/demo" "$(LIBDIR)/docs" \
		"$(LIBDIR)/grammar"
	$(INSTALL) -m 0755 $(BIN) "$(LIBDIR)/bin/nod3c"
	printf '%s\n' '#!/usr/bin/env python3' \
		'"""nod3 launcher (installed layout): forwards to' \
		'../lib/nod3/tools/nod3.py. Resolves symlinks, so linking this' \
		'file onto PATH keeps working. Needs Python 3; bin/nod3c alone' \
		'needs none. See INSTALL.md."""' \
		'import os' 'import sys' 'from pathlib import Path' '' \
		'root = Path(__file__).resolve().parent.parent' \
		'os.execv(sys.executable,' \
		'         [sys.executable,' \
		'          str(root / "lib" / "nod3" / "tools" / "nod3.py"),' \
		'          *sys.argv[1:]])' \
		> "$(DEST)/bin/nod3"
	chmod 0755 "$(DEST)/bin/nod3"
	printf '%s\n' '#!/bin/sh' \
		'# nod3c forwarder (installed layout): the real compiler lives in' \
		'# ../lib/nod3/bin/ so its exe-relative ../std lookup and' \
		'# tools/nod3.py root detection work unchanged. Resolves symlinks,' \
		'# so linking this file onto PATH keeps working. No Python needed.' \
		'self=$$0' \
		'while [ -L "$$self" ]; do' \
		'  dir=$$(CDPATH= cd -- "$$(dirname -- "$$self")" && pwd)' \
		'  self=$$(readlink "$$self")' \
		'  case $$self in /*) ;; *) self=$$dir/$$self ;; esac' \
		'done' \
		'dir=$$(CDPATH= cd -- "$$(dirname -- "$$self")" && pwd)' \
		'exec "$$dir/../lib/nod3/bin/nod3c" "$$@"' \
		> "$(DEST)/bin/nod3c"
	chmod 0755 "$(DEST)/bin/nod3c"
	$(INSTALL) -m 0644 std/*.n3 std/README.md "$(LIBDIR)/std/"
	$(INSTALL) -m 0644 include/*.h "$(LIBDIR)/include/"
	$(INSTALL) -m 0644 tools/*.py tools/*.n3 "$(LIBDIR)/tools/"
	$(INSTALL) -m 0644 docs/spec/*.md LLM_SPEC.md LLM_SPEC_CORE.md \
		"$(LIBDIR)/spec/"
	$(INSTALL) -m 0644 docs/*.md "$(LIBDIR)/docs/"
	$(INSTALL) -m 0644 grammar/*.gbnf "$(LIBDIR)/grammar/"
	$(INSTALL) -m 0644 README.md INSTALL.md BUILDING.md docs/PACKAGES.md \
		docs/GENERAL_LANGUAGE.md LICENSE NOTICE "$(DEST)/"
	cp -R examples/general "$(LIBDIR)/examples/"
	cp -R demo/logvault "$(LIBDIR)/demo/"
	rm -rf "$(LIBDIR)/demo/logvault/__pycache__" \
		"$(LIBDIR)/demo/logvault/bench-results.json" \
		"$(LIBDIR)/examples/general/__pycache__"
	@echo "installed NOD3 to $(DEST) (add $(PREFIX)/bin to PATH; see INSTALL.md)"

# Removes exactly the entries install creates (plus the program
# cache under lib/nod3/build_general/ that tools/nod3.py may have
# written into a writable prefix). Refuses empty or root PREFIX.
uninstall:
	@test -n "$(PREFIX)" && test "$(PREFIX)" != "/" || \
		{ echo "uninstall: refusing PREFIX='$(PREFIX)'"; exit 1; }
	rm -f "$(DEST)/bin/nod3c" "$(DEST)/bin/nod3" \
		"$(DEST)/README.md" "$(DEST)/INSTALL.md" "$(DEST)/BUILDING.md" \
		"$(DEST)/PACKAGES.md" "$(DEST)/GENERAL_LANGUAGE.md" \
		"$(DEST)/LICENSE" "$(DEST)/NOTICE"
	rm -rf "$(LIBDIR)"
	-rmdir "$(DEST)/lib" "$(DEST)/bin" 2>/dev/null
	@echo "uninstalled NOD3 from $(DEST)"
