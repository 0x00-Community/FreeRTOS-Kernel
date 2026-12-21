#!/bin/sh
# usage: qemu/build.sh NAME [extra cflags]  ->  qemu/out/NAME.elf
# Builds in the freertos-build docker image (riscv64-unknown-elf-gcc 14).
#   build.sh test                                                     positive
#   build.sh neg "-DNEGATIVE"                                         no lock / no mutex: must FAIL
#   build.sh noipi "-DNEGATIVE_NO_IPI -Wl,--wrap=vPortYieldCore"      no yield interrupt: must FAIL
#   build.sh notick "-DNEGATIVE_NO_TICK -Wl,--wrap=xPortIncrementTick" tick count stuck: must FAIL
set -e
H=$(cd "$(dirname "$0")" && pwd); T=$(cd "$H/.." && pwd); K=$(cd "$T/../.." && pwd); NAME=$1; EXTRA="$2"
mkdir -p "$H/out"
tar -C "$T" --exclude=out -c . | docker run -i --rm --platform linux/amd64 -v "$K":/k:ro freertos-build sh -c "
mkdir -p /w && tar -x -C /w && cd /w &&
riscv64-unknown-elf-gcc -march=rv64imac_zicsr -mabi=lp64 -mcmodel=medany -O2 -g -Wall -Wextra -Werror -Wno-unused-parameter \
 -ffreestanding -fno-builtin -nostdlib -I. -Iqemu -Iqemu/chip -Ilibc -I/k/include -I/k/portable/GCC/RISC-V -DconfigNUMBER_OF_CORES=2 $EXTRA \
 -T qemu/link.ld qemu/start.S qemu/platform.c main.c /k/tasks.c /k/queue.c /k/list.c /k/portable/MemMang/heap_4.c \
 /k/portable/GCC/RISC-V/port.c /k/portable/GCC/RISC-V/portASM.S -lgcc -o $NAME.elf 1>&2 && cat $NAME.elf" > "$H/out/$NAME.elf"
