#!/bin/bash
# usage: run.sh ELF [smp]  — run on QEMU virt, 30 s limit; exit 0 = test device PASS
ELF=$1; SMP=${2:-2}
qemu-system-riscv64 -machine virt -smp $SMP -m 64M -bios none -nographic -monitor none -serial stdio -kernel "$ELF" &
P=$!
( sleep 30; kill $P 2>/dev/null && echo "TIMEOUT 30s" ) & W=$!
wait $P; R=$?
kill $W 2>/dev/null
exit $R
