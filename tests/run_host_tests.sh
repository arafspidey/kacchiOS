#!/bin/sh
# Native userspace allocator test (no privileged CPU instructions).
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
gcc -O2 -Wall -Wextra -Werror -ffreestanding -fno-builtin -I. \
    -DMEMORY_HOST_TEST memory.c memory_test.c tests/host_runner.c -o "$tmp/memtest"
"$tmp/memtest"
