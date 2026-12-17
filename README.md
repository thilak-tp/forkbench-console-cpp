# ForkBench

ForkBench is a small Windows console program that lists what is in a PC, runs a short benchmark of the processor, memory, graphics card, and system drive, and prints one weighted score.

A full run is meant to finish in well under a minute on a fast PC. The program is one native executable. It does not install anything, and it does not need a vendor GPU SDK.

Windows x64 only. Version 1.0.0.

## What it shows

- **Processor:** name, cores, performance and efficiency layout, clocks, caches, and instruction sets
- **Graphics:** each adapter, video memory, driver, DirectX feature level, and the connected display
- **Memory:** installed RAM, free space, slots, channels, type, speed, and each stick
- **Storage:** disks, bus type, sector size, and free space on each volume
- **Windows:** edition, build, firmware, Secure Boot, power plan, and security features

The graphics card used for the score is marked in the report. The Windows software renderer is listed and is not tested.

## What it measures

| Part | Test |
| --- | --- |
| Processor | One core and all physical cores, whole-number math, decimal math, and vector math |
| Memory | Read, write, copy, and response time |
| Graphics | DirectX compute and a video-memory copy, with no window |
| Storage | Large sequential reads and writes, then small random reads and writes |

The disk test writes `ForkBench_scratch.bin` on the Windows temporary drive and deletes it when that phase ends, including if you cancel. A full run uses a 512 MB file. `--quick` uses 128 MB. The drive needs that much space plus about 256 MB free.

Press Ctrl+C to stop. Press it again to quit immediately.

## Score

**1000** is a typical home desktop, not a perfect score and not "this PC." Faster hardware scores higher. The bar on screen fills at 2000.

| Part | Weight |
| --- | --- |
| Processor | 30% |
| Graphics | 25% |
| Storage | 20% |
| Memory | 15% |
| Platform | 10% |

The platform part covers memory channels, memory type and speed, the Windows drive, and the firmware. `--no-gpu` and `--no-disk` leave that part out and rescale the rest.

| Score | Tier |
| --- | --- |
| under 600 | Entry |
| under 1100 | Mainstream |
| under 1600 | Performance |
| under 2300 | High performance |
| under 3200 | Enthusiast |
| 3200 and above | Extreme |

`CONTEXT.md` is the full record of the tests, the reference numbers, and the limits of each measurement.

## Build

You need CMake and MinGW-w64 g++. Direct3D 11 is used at run time and is already part of Windows 10 and 11.

```
build.bat
build\forkbench.exe
```

Or:

```
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

## Run

| Command | What it does |
| --- | --- |
| `forkbench` | Show the PC, wait 2 seconds, then run the full benchmark |
| `forkbench --yes` | Start immediately |
| `forkbench --quick` | Shorter tests and a smaller temporary file |
| `forkbench --specs-only` | Show the PC and skip the tests |
| `forkbench --no-gpu` | Skip graphics |
| `forkbench --no-disk` | Skip the disk |
| `forkbench --self-test` | Check the score math without stressing the PC |
| `forkbench --help` | Show the same list |

Exit code 0 means the report finished. Exit code 1 means bad arguments or a failed self-test. Exit code 3 means the run was cancelled.
