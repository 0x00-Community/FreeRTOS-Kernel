# RISC-V SMP port: two-core tests (QEMU virt and T-Head C920)

<!-- cspell:ignore virt noipi notick DNEGATIVE msmpr SMPEN mcor -->

Not part of the upstream PR (drop this directory before opening it upstream).

`main.c` and `FreeRTOSConfig.h` are shared. Platform code is in `qemu/` and `c920/`.
`test_platform.h` holds the clock and CLINT addresses, `platform.c` the output, `start.S` the boot code.

Cases: the tick advances (busy-wait on the time CSR for 20 tick periods), vTaskDelay(100)
measured with the time CSR, affinity (a task pinned to each core runs only there),
critical section across cores (4 tasks x 20000 unprotected-RMW increments),
cross-core wake (a semaphore given on core 0 wakes a task pinned to core 1; needs msip),
and a mutex across cores.

Each negative build removes one thing the port provides and must FAIL:

| build | option | must fail |
|---|---|---|
| neg | `-DNEGATIVE` | critical_shared_counter, mutex_shared_counter |
| noipi | `-DNEGATIVE_NO_IPI -Wl,--wrap=vPortYieldCore` | affinity_core1_ran, cross_core_wake |
| notick | `-DNEGATIVE_NO_TICK -Wl,--wrap=xPortIncrementTick` | tick_advances |

## QEMU

    qemu/build.sh test && qemu/run.sh qemu/out/test.elf          # expect ALL PASS, exit 0
    qemu/build.sh neg "-DNEGATIVE" && qemu/run.sh qemu/out/neg.elf # and noipi, notick as above

Builds in the docker image `freertos-build`. Needs `qemu-system-riscv64` on the host.
`run.sh` kills QEMU after 30 s.

## C920 (KS1 board, M mode, nothing written to NOR)

    c920/build.sh test
    BOARD=user@host SSHPASS=... c920/run.sh test

`run.sh` copies the image and `c920run.c` to the board host and checks the copy's sha256.
Then, holding the board lock, it runs `c920run run`:
- DMA the image to `0x1_C000_0000`;
- point both cores at it (C920 block `0x0A23_9000`: core 0 at `+0x0`/`+0x4`, core 1 at `+0xC`/`+0x10`);
- release core 0, then core 1, from reset in M mode;
- print the log that the cores write back to DDR (`th.dcache.cva`).

Every run times out after 30 s (a timeout is a failure) and ends with `c920run reset`, a soft reset of the card.
After the reset the NOR firmware is running again.

C920 facts this depends on:
- `start.S` sets `msmpr.SMPEN` and invalidates the L1 (`mcor`) before turning on the caches.
- The tick uses hart 0's `mtimecmp` at `0x0400_4000`, written as two 32-bit words. The CLINT does not take 64-bit stores; `portasmMTIMECMP_32BIT_ACCESS`.
- The time is read from the `time` CSR, because there is no memory-mapped `mtime`.

Known issue: about one start in ten never reaches the first instruction's stage write.
The released core's PC stays at the entry + 4. This is the host-driven boot (holding cores that run the NOR firmware in reset), not the port.
A run that starts passes.
