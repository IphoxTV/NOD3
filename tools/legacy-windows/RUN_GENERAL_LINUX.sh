#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
source_file="${1:-examples/general/mod_main.n3}"
mkdir -p build_general
gcc -O2 -std=c11 -Wall -Wextra -Werror -Iinclude src/nod3c.c -lm -o build_general/nod3c
build_general/nod3c --general "$source_file" build_general/nod3_program.c
gcc -O2 -std=c11 -Wall -Wextra -Werror -Iinclude build_general/nod3_program.c -lm -o build_general/nod3_program
shift || true
./build_general/nod3_program "$@"
