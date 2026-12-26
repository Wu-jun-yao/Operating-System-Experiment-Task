#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
cp -r code "$tmp/test"
cp checks/boundary.c "$tmp/test/kern/schedule/"
cd "$tmp/test"
make -j3 'LDFLAGS=-m elf64lriscv -nostdlib --gc-sections --wrap=sched_init' >build.log 2>&1 || { tail -35 build.log; exit 1; }
timeout 6 qemu-system-riscv64 -machine virt -nographic -bios default -device loader,file=bin/ucore.img,addr=0x80200000 >result.log 2>&1 || test "$?" = 124
cat result.log
test "$(grep -c 'BOUNDARY .* PASS' result.log)" = 4
grep -q 'init check memory pass' result.log
