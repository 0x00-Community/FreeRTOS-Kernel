# RISC-V SMP port: two-core test on QEMU virt

<!-- cspell:ignore virt noipi DNEGATIVE -->

Not part of the upstream PR (drop this directory before opening it upstream).

    ./build.sh test && ./run.sh out/test.elf                       # expect ALL PASS, exit 0
    ./build.sh neg "-DNEGATIVE" && ./run.sh out/neg.elf            # expect FAIL on both shared counters
    ./build.sh noipi "-DNEGATIVE_NO_IPI -Wl,--wrap=vPortYieldCore" && ./run.sh out/noipi.elf   # expect FAIL on core 1 / cross-core wake

Cases: tick (vTaskDelay 100), affinity (task pinned to each core runs only there),
critical section across cores (4 tasks x 20000 unprotected-RMW increments),
cross-core wake (semaphore given on core 0 wakes a task pinned to core 1, needs msip),
mutex across cores.  run.sh kills QEMU after 30 s.

Result 2026-12-21 (QEMU 11.1.4, -smp 2): positive ALL PASS (10/10 runs);
neg FAIL 42429/80000 and 10813/20000; noipi FAIL core1 0/20000, wake 0/2000.
