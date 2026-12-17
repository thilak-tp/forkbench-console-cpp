# ForkBench context

ForkBench 1.0.0 is a 64-bit Windows console program. It prints a detailed inventory of the PC, runs a short but heavy benchmark of the processor, memory, graphics card, and system drive, then turns those results into one weighted score.

This file is the project source of truth. Read it before changing behavior, and update it when the scoring model, benchmark method, or report layout changes. Reference numbers in `src/score.hpp` and in the scoring section below must stay identical.

## Goals

- One small native executable. No installers, no runtime frameworks, no vendor SDKs.
- Show basic and advanced specifications for the processor, graphics card, video memory, RAM, storage, and Windows.
- Stress each part hard enough to show its real limit, then stop. A full run is meant to finish in well under a minute on a fast PC, longer only when a hard drive is slow.
- Print every raw measurement next to the score so the number can be checked.
- Weight each part by how much it contributes to general PC performance.
- Use plain words and color so a person can read the report without a glossary.

## Non-goals

- A game-scene frame-rate test, a ray-tracing test, or a multi-hour sustained disk fill.
- Vendor libraries (NVAPI, ADL, CUDA, OpenCL). GPU work uses Direct3D 11 compute so the tool still builds with the system compiler.
- Kernel drivers, admin rights, or reading another user's data.
- A cross-platform build. The program is Windows x64 only.
- A JSON export. The report is text.

## Build and run

Requirements: CMake, MinGW-w64 g++ (first built with g++ 15.2), and the Windows headers that ship with MinGW. Direct3D 11 and `d3dcompiler_47.dll` must be present at run time. They are part of Windows 10 and 11.

```
build.bat
build\forkbench.exe
```

Manual configure:

```
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

The executable is `build\forkbench.exe`. C++17, 64-bit only, static `libgcc` and `libstdc++`, `-O3`, and no whole-program AVX2. AVX2 kernels live in `src/simd.cpp` with a function target attribute so older CPUs can still load the program.

Commands:

| Command | What it does |
| --- | --- |
| `forkbench` | Inventory, 2 second countdown, full benchmark, score |
| `forkbench --yes` | Skip the countdown |
| `forkbench --quick` | Shorter runs and a smaller scratch file |
| `forkbench --specs-only` | Inventory only |
| `forkbench --no-gpu` | Skip graphics and leave that weight out |
| `forkbench --no-disk` | Skip the disk and leave that weight out |
| `forkbench --self-test` | Parser and scoring checks, no hardware stress |
| `forkbench --help` | Usage |

Ctrl+C cancels between phases and deletes the scratch file. A second Ctrl+C exits immediately. Exit code 0 means the report finished, 1 means bad arguments or a failed self-test, 3 means the run was cancelled.

Timed lengths:

| Phase | Full | `--quick` |
| --- | --- | --- |
| Processor | 1.00 s each kernel | 0.45 s |
| Memory | 0.80 s each pass | 0.35 s |
| Graphics | 1.10 s | 0.55 s |
| Disk | 1.50 s each pass | 0.70 s |
| Scratch file | 512 MB | 128 MB |
| Sequential byte cap | 8 GB | 1 GB |

The scratch file is `ForkBench_scratch.bin` on a fixed drive, preferring `%TEMP%`. The data is incompressible. The file is removed when the disk phase ends, including when the run is cancelled. Free space must cover the file plus 256 MB or the disk test is skipped.

## Report

The console is switched to UTF-8 and virtual-terminal color when stdout is a real console. Piped output stays plain text.

Section colors:

| Section | Color |
| --- | --- |
| Processor | Cyan |
| Graphics | Magenta |
| Memory | Blue |
| Storage | Yellow |
| Windows | Green |
| Score and benchmark title | Bold yellow |

Labels are dim cyan. Values are bright white. Each graphics card, memory stick, and disk is a bullet. The card used for the score is tagged "used for the score". The Microsoft software renderer is tagged "not tested" and is never timed.

During a test, one status line shows the current step (`Testing one core, whole-number math`, and so on). On a console that line is overwritten in place and cleared before the results. When stdout is not a console, each step is its own line.

The score table prints a 20-cell bar. The bar is full at 2000. The number is colored by tier: under 600 red, under 1100 cyan, under 1600 green, under 2300 magenta, and 2300 and above yellow. The tier word is followed by a short phrase: Entry is modest everyday hardware, Mainstream is a capable everyday PC, Performance is quicker than a typical home PC, High performance is well above a typical home PC, Enthusiast is a very fast machine, Extreme is among the fastest this scale measures.

Words the report uses for the measurements:

| On screen | Meaning |
| --- | --- |
| One core, whole numbers | Single-thread integer mix, billion operations per second |
| One core, decimal math | Single-thread FP64 |
| All cores, whole numbers | Multi-core integer mix, plus percent of a perfect scale-up |
| All cores, AVX2 vector math | Multi-core FP32 SIMD. SSE2 is named when AVX2 and FMA are missing |
| Read / write / copy speed | Memory bandwidth. Copy counts bytes read and bytes written |
| Response time | Pointer-chase latency |
| Versus its ceiling | Read speed divided by the theoretical DRAM peak |
| Compute | GPU FP32 |
| Video memory | Device-memory copy, bytes read plus bytes written |
| Large reads / large writes | Sequential disk |
| Small reads / small writes | 4K random, with the queue depth and the one-at-a-time latency |

"Before the test" is the Windows power reading taken while the inventory is collected. It is not the clock used during the benchmark. Boost is listed separately. A high AVX2 result means the cores did turbo while the test was running.

Capacities use binary units (1 GB = 1024³ bytes). Rates use decimal units (1 MB/s = 1,000,000 bytes/s).

## What the inventory collects

Processor, from CPUID, `GetLogicalProcessorInformationEx`, the registry, and `CallNtPowerInformation`:

- Brand, vendor, family, model, stepping
- Sockets, physical cores, logical processors, hybrid performance and efficiency split, hyper-threading
- One pin per physical core (group and affinity mask), used later by the benchmark
- L1, L2, and L3 size, associativity, line size, and instance count
- Base, boost, timer (TSC), and the live clock range from before the test
- Instruction sets, including AVX2, FMA, and AVX-512 subsets when present
- Address width, no-execute, invariant TSC, Intel VMX or AMD SVM, hypervisor bit
- Socket, voltage, serial, and part from SMBIOS when the firmware provides them

The largest single last-level cache instance is the L3 size used for the memory working set. Cache instances are not summed across groups.

Graphics and video memory, from DXGI and D3D11:

- Every adapter, including the software adapter, marked as such
- Vendor, device, subsystem, and revision, printed in full hex
- Dedicated video memory, dedicated system memory when it is non-zero, and shared memory
- DXGI local budget and current usage when `IDXGIAdapter3` is available
- Highest D3D11 feature level
- Driver version and date from the display class registry key
- Active outputs, resolution, and refresh
- Hardware-accelerated GPU scheduling (`HwSchMode`: 2 is On, 1 is Off, anything else is the Windows default)

The tested adapter is the non-software adapter that is not vendor `0x1414` and that has the most dedicated video memory. If dedicated memory is zero, shared memory divided by 32 is used so an integrated GPU can still win when it is the only hardware adapter. `primaryGpuIndex` is the index in the adapter list, which matches `EnumAdapters1` order.

RAM, from `GlobalMemoryStatusEx`, `GetPerformanceInfo`, and SMBIOS Type 16 and Type 17:

- Installed, usable, available, load
- Commit limit, available commit, commit peak, approximate page file
- Page size and large-page minimum
- Slots, maximum capacity, error correction
- Each populated module: locator, bank, manufacturer, part, serial, size, type, form factor, rank, rated speed, configured speed, voltage
- Channel count
- Theoretical peak from channels and configured MT/s on a 64-bit DIMM bus

Channel count prefers letters A–H after `CHANNEL`, otherwise after `DIMM`. The same letter on different `ControllerN` indexes counts as separate channels, which is how some laptops label both SODIMMs `ChannelA`. Two sticks on the same controller and the same letter stay one channel. Locators with neither a letter nor a controller index use an estimate, and the report says so: one module is one channel, eight or more slots with four or more modules is four, otherwise two or more modules is two.

`GetPerformanceInfo` returns page counts. Those values are multiplied by the page size before they are shown as bytes.

Storage, from physical-drive IOCTLs and volume APIs:

- Model, serial, firmware, bus, size
- SSD versus HDD from seek penalty, TRIM, and bus type
- TRIM, command queueing, logical and physical sector size
- Volumes: letter, label, filesystem, capacity, free space, and whether Windows is on that volume
- Optical and network volumes are listed and are not benchmarked

Windows and firmware:

- Edition, display version, edition id, build, UBR, build lab, architecture
- Computer name, user, Windows folder, uptime, install date
- UEFI or legacy BIOS, Secure Boot, virtualization-based security, memory integrity, hypervisor
- Active power plan
- Data execution prevention and whether the lock-memory privilege is enabled
- Process, thread, and handle counts, paged pool, non-paged pool
- BIOS vendor, version, and date
- System manufacturer, product, family, UUID
- Motherboard manufacturer, product, and version

Placeholder SMBIOS strings such as "To be filled by O.E.M." are hidden.

## Benchmark method

The process is raised to high priority for the timed section and restored afterward. Workers are pinned with `SetThreadGroupAffinity`.

Multi-core processor and memory tests use one worker per physical core, on one logical processor of that core. Hyper-thread siblings are not used for those tests, because they share the same execution resources and would not raise the peak. Efficiency cores are included. The single-thread tests pin to the highest efficiency class, which is a performance core on a hybrid CPU.

The integer mix is a serial dependency chain, about two multiplies per iteration. It follows clock speed more than core width. The vector test is the one that fills the execution units.

### Processor

Four kernels. Each is calibrated with a short probe and then timed for the length in the table above.

1. Single-thread integer mix. Reported as iterations per second, shown as billion operations per second.
2. Single-thread FP64. Eight independent scalar multiply-adds, 16 FLOPs per iteration.
3. Multi-core integer mix. The same integer kernel, one worker per physical core. Scale-up is multi-core throughput divided by single-thread throughput times core count.
4. Multi-core SIMD FP32. AVX2 and FMA when both exist: eight independent 8-wide FMAs, 128 FLOPs per iteration. Otherwise SSE2, 64 FLOPs per iteration.

Results the compiler could delete are returned and consumed. AVX-512 is detected and printed. It is not a separate timed kernel.

### Memory

The buffer is at least 64 MB and at least four times the last-level cache instance. It prefers 256 MB when more than 768 MB is free, and it is capped at 512 MB and at one fifth of available RAM. The test is skipped when the buffer would be under 32 MB or when available RAM is under three times the buffer. Pages are touched before the timer starts. Large pages are used when the lock-memory privilege is enabled and the large-page minimum is at least 4 KB.

- Read: vector loads, checksum kept
- Write: non-temporal stores
- Copy: load plus non-temporal store

Copy bandwidth counts bytes read plus bytes written, the STREAM convention. That number is comparable to read bandwidth on a half-duplex DRAM bus. AVX2 copies are used when the CPU has AVX2. FMA is not required for the memory kernels. Otherwise the copies are SSE2.

Latency is a single-thread pointer chase through a randomized 64-byte cycle. The working set is at least 64 MB and four times L3, capped at 128 MB. The timer is outside the chase loop. The chase thread is pinned to the highest efficiency class.

On a machine with more than one NUMA node the allocation is still one block. The report says so.

### Graphics

Headless Direct3D 11 compute on the adapter chosen above. Shaders are compiled at run time with `D3DCompile` to `cs_5_0`. There is no swap chain and no window.

- FP32: 2,048 groups of 64 threads (131,072 threads), eight independent `mad` chains, 16 FLOPs per iteration per thread, and an unconditional write so the compiler keeps the work. Each dispatch is kept near 200 ms so Timeout Detection and Recovery does not reset the device. GPU timestamp queries are preferred, with a CPU timer fallback.
- Video memory: structured-buffer copy of `float4`. Bytes counted are reads plus writes. The buffer is usually 256–512 MB, or half of dedicated memory, and 64 MB when the adapter has no dedicated memory. It shrinks to 32 MB if the first allocation fails.

If the device is below feature level 11.0, the graphics score is zero and the report says why. This measures compute throughput and device-memory bandwidth, not game frame rate. A portable shader lands under a vendor's marketed peak even when the copy test is close to the memory bus.

### Storage

I/O is unbuffered, write-through, and overlapped, aligned to the larger of the volume's logical sector and the system disk's physical sector. There is no completion-port skip-success flag. Each slot's `OVERLAPPED` is the first member, and a completion is resubmitted on that same slot because completions can finish out of order.

Sequential work uses queue depth 4 and 1 MB chunks. Random 4K uses queue depth 64 on NVMe and 32 otherwise, then a short queue-depth-1 pass for average latency. The random phase stops issuing new requests when time runs out and drains what is already in flight. It does not cancel those requests.

If unbuffered I/O cannot be opened, the disk is not scored. Buffered timings are not substituted, because the Windows cache would report RAM speed as disk speed. Write-through means the sequential write is closer to flushed NAND speed than to the drive's SLC-cache burst. A short run can still include the controller's own cache. The report says so. The 4K queue and duration do not reach the peak IOPS printed on a fast NVMe drive's box.

## Scoring

`src/score.hpp` holds the weights and the reference values. A subscore of 1000 means the measurement matched the reference below. The scale is linear and uncapped, so a fast part can score well above 1000. Subscores are not clamped. A missing or failed measured test scores 0. An unknown platform fact scores a neutral 1000, so a missing SMBIOS table does not zero the machine.

The reference is a mid-range desktop, not "this computer." Landing near 1000 means "about that class."

| Domain | Weight | Why this weight |
| --- | --- | --- |
| Processor | 30% | General compute: responsiveness and throughput |
| Graphics | 25% | Parallel compute and graphics capability |
| Storage | 20% | Load times and data movement |
| Memory | 15% | Feeds the processor |
| Platform | 10% | Channels, DRAM type and speed, Windows drive, firmware |

Processor subscore = 30% single-thread integer + 10% FP64 + 35% multi-core integer + 25% SIMD.

| Processor reference (1000 points) | Value |
| --- | --- |
| Integer mix, 1 thread | 0.50 billion iterations/s |
| FP64, 1 thread | 12 GFLOP/s |
| Integer mix, all cores | 4.0 billion iterations/s |
| SIMD FP32, all cores | 500 GFLOP/s |

The integer reference is set for a latency-bound chain, not for peak retirement width. Do not retune it just because a wide core scores under 1000 on that kernel.

Graphics subscore = 60% FP32 compute + 40% device-memory copy.

| Graphics reference | Value |
| --- | --- |
| FP32 compute | 8 TFLOP/s |
| Device memory copy | 350 GB/s (bytes read plus bytes written) |

Memory subscore = 65% bandwidth + 35% latency. Bandwidth itself is 70% copy + 30% read.

| Memory reference | Value |
| --- | --- |
| Copy | 40 GB/s |
| Read | 48 GB/s |
| Latency | 80 ns (score = 1000 × 80 / measured) |

Storage subscore = 30% sequential read + 20% sequential write + 30% 4K random read + 20% 4K random write.

| Storage reference | Value |
| --- | --- |
| Sequential read | 3,500 MB/s |
| Sequential write | 3,000 MB/s |
| 4K random read | 400,000 IOPS |
| 4K random write | 300,000 IOPS |

Platform subscore = 30% channels + 20% DRAM type + 20% configured speed + 20% Windows-drive kind + 10% firmware.

| Platform factor | Points |
| --- | --- |
| No modules, or channel count unknown | 1000 |
| 1 / 2 / 3 / 4 / 8 channels | 550 / 1000 / 1150 / 1300 / 1500 |
| DDR or DDR2 | 400 |
| DDR3 or LPDDR3 | 650 |
| LPDDR4 | 900 |
| DDR4 | 1000 |
| LPDDR5 | 1100 |
| DDR5 | 1150 |
| Any other known type | 800 |
| Unknown type | 1000 |
| Speed, DDR4 and older | 1000 at 3200 MT/s, linear, clamped from 200 to 1800 |
| Speed, DDR5 or LPDDR5 | 1000 at 5600 MT/s, linear, same clamp |
| Speed missing, or type unknown | 1000 |
| No system disk found | 1000 |
| NVMe SSD | 1000 |
| Other SSD | 850 |
| Other disk | 700 |
| HDD, or a drive with a seek penalty | 400 |
| UEFI | 1000 |
| Legacy BIOS | 800 |
| Firmware unknown | 1000 |

`--no-gpu` and `--no-disk` drop that weight and renormalize the rest so the remaining weights sum to 1. A graphics card or disk that was tested and failed stays in the average as zero.

Tiers from the final score:

| Score | Tier | Phrase on screen |
| --- | --- | --- |
| under 600 | Entry | modest everyday hardware |
| under 1100 | Mainstream | a capable everyday PC |
| under 1600 | Performance | quicker than a typical home PC |
| under 2300 | High performance | well above a typical home PC |
| under 3200 | Enthusiast | a very fast machine |
| 3200 and above | Extreme | among the fastest this scale measures |

These tiers are labels for the scale above. They are not a pass or fail result.

Change a reference only when a real run is off by an order of magnitude, and change `src/score.hpp` and this file together.

## Source map

```
CONTEXT.md              this file
CMakeLists.txt          g++ / MinGW build, C++17, static libstdc++
build.bat               configure and build Release
src/version.hpp         name and version
src/format.hpp          numbers, bytes, trimming
src/types.hpp           inventory and result records
src/options.hpp         command-line options and timings
src/cancel.hpp          Ctrl+C flag
src/winutil.hpp         Win32 helpers, timers, registry, handles
src/console.hpp/.cpp    UTF-8 console, colors, live status line
src/smbios.hpp/.cpp     firmware table parser
src/collect.hpp
src/collect.cpp         ties the collectors together
src/collect_cpu.cpp
src/collect_gpu.cpp
src/collect_memory.cpp
src/collect_storage.cpp
src/collect_os.cpp
src/simd.hpp/.cpp       AVX2 and SSE2 kernels
src/bench.hpp
src/bench_cpu.cpp
src/bench_memory.cpp
src/bench_gpu.cpp
src/bench_storage.cpp
src/score.hpp/.cpp      weights, references, tiers
src/report.hpp/.cpp     colored text report
src/selftest.cpp        SMBIOS fixture, channel identity, score identity
src/main.cpp
```

Linked libraries: `d3d11`, `dxgi`, `d3dcompiler_47`, `powrprof`, `ole32`, `advapi32`, `psapi`, `user32`.

## Decisions

- C++17 and the Win32 API only.
- Specs are read without admin rights. If a query fails, that line is omitted or marked unknown and the rest of the report still runs.
- The score is a weighted sum of absolute performance, not a percentage of this PC's theoretical peak. The DRAM ceiling is printed beside the memory result so efficiency is visible without changing the score.
- Hybrid CPUs count efficiency cores in the multi-core tests. Single-thread tests pin to the highest efficiency class.
- The graphics target is chosen by dedicated video memory among hardware adapters.
- The report names parts in everyday language. The scoring math still uses the technical quantities in the tables above.
- COM is initialized once for the process (`COINIT_MULTITHREADED`) and released only when that call returned `S_OK`.

## Limitations

- Graphics work is compute and device-memory bandwidth, not rasterization, mesh shaders, or ray tracing. The FP32 figure is a portable shader, so it sits under a marketed peak even when the copy test is near the bus limit.
- Storage is a short write-through test. Sequential write is closer to sustained NAND than to an SLC burst. 4K IOPS at queue depth 64 do not show the maximum a fast NVMe drive can do.
- Multi-socket memory bandwidth is under-measured because the buffer is allocated on one node.
- Clocks and scores move with the power plan, thermals, background load, and virtualization-based security. The report shows the power plan and whether a hypervisor is running.
- "Before the test" clocks are not the clocks during the benchmark.
- SMBIOS channel detection uses letters and controller indexes. Locators with neither use an estimate, and the report says so.
- AVX-512 is detected and printed. It is not a separate timed kernel.
- There is no JSON export.

## Status

Version 1.0.0. Collectors, four benchmark domains, the weighted score, the colored report, and `--self-test` are implemented and build with MinGW.

`--self-test` passes. It checks an SMBIOS memory fixture (including a placeholder manufacturer that must be hidden, and two controllers that both say Channel A counting as two channels) and checks that an all-reference machine scores 1000 in every part, including after the graphics weight is removed.

A full run on the development laptop completed: 12th Gen i7-12650H, RTX 3070 Ti Laptop, 32 GB dual-channel DDR4-3200, Samsung PM9A1 NVMe, Windows 11 with memory integrity on. The score was 893, Mainstream. Memory read was about 85% of the 51.2 GB/s ceiling, video-memory copy was about 412 GB/s, and sequential read was about 6.45 GB/s. The references were left as written because the results sat on the intended scale, not tens or tens of thousands.
