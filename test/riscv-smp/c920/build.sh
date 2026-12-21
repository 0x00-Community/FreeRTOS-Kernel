#!/bin/sh
# usage: c920/build.sh NAME [extra cflags]  ->  c920/out/NAME.elf and NAME.bin
# Same cases and NEGATIVE_* options as qemu/build.sh, for the C920 (RV64GC,
# lp64d, T-Head cache instructions).  Builds in the freertos-build image.
set -e
H=$(cd "$(dirname "$0")" && pwd); T=$(cd "$H/.." && pwd); K=$(cd "$T/../.." && pwd); NAME=$1; EXTRA="$2"
mkdir -p "$H/out"
tar -C "$T" --exclude=out -c . | docker run -i --rm --platform linux/amd64 -v "$K":/k:ro freertos-build sh -c "
mkdir -p /w && tar -x -C /w && cd /w &&
riscv64-unknown-elf-gcc -march=rv64imafdc_zicsr_zifencei_xtheadcmo_xtheadsync -mabi=lp64d -mcmodel=medany -O2 -g \
 -Wall -Wextra -Werror -Wno-unused-parameter \
 -ffreestanding -fno-builtin -nostdlib -I. -Ic920 -Ic920/chip -Ilibc -I/k/include -I/k/portable/GCC/RISC-V -DconfigNUMBER_OF_CORES=2 $EXTRA \
 -T c920/link.ld c920/start.S c920/platform.c main.c /k/tasks.c /k/queue.c /k/list.c /k/portable/MemMang/heap_4.c \
 /k/portable/GCC/RISC-V/port.c /k/portable/GCC/RISC-V/portASM.S -lgcc -o $NAME.elf 1>&2 &&
riscv64-unknown-elf-objcopy -O binary -j .text -j .rodata -j .data $NAME.elf $NAME.bin 1>&2 &&
tar -c $NAME.elf $NAME.bin" | tar -x -C "$H/out"
