#!/bin/bash
# Run `make clean` in every IOT subdirectory except the Tests ones.
#
# The shebang is load-bearing: without one the kernel hands the script back
# ENOEXEC, and while a build from an interactive shell survives on the shell's
# fallback, anything that execs it directly (a build system, a chroot under
# qemu-user) dies instead.
#
# Everything is relative to this directory, run through "make -C IOTs clean".

cd "$(dirname "$0")" || exit 1

for F in $(find * -type d -not -name Tests); do
    cd "$F"
    pwd
    make clean
    cd ..
done
