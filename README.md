# C Operating Systems Projects

This repository is a small portfolio of C systems programming work focused on storage, concurrency, file I/O, and Linux-style tooling. The projects started as operating systems coursework and were cleaned up into standalone, documented codebases that are easier to review on GitHub.

## Featured Projects

| Project | Core Concepts | What It Shows |
| --- | --- | --- |
| [RAID Sector Mapper](./projects/raid-sector-mapper) | RAID 0/01/10/4/5, logical-to-physical sector mapping, deterministic file output | Low-level arithmetic reasoning, exact output formatting, procedural C design |
| [Text ZIP Compressor](./projects/text-zip-compressor) | `pthreads`, mutexes, condition variables, worker queues, `zlib` | Multithreaded systems programming, ordered output under parallel execution, performance-oriented C |

## What This Repository Demonstrates

- Clean C11 code organized into small, understandable modules
- Comfort with systems topics beyond textbook exercises
- Practical use of Linux-oriented build and runtime workflows
- Both single-threaded and multithreaded problem solving
- Attention to correctness, deterministic behavior, and public-facing documentation

## Quick Start

### RAID Sector Mapper

```bash
cd projects/raid-sector-mapper
make
echo "5 4 1 6 raid5.txt" | ./raid
cat raid5.txt
```

### Text ZIP Compressor

```bash
cd projects/text-zip-compressor
make
./tzip sample-data
```

This creates a `text.tzip` archive in the current directory. The Text ZIP project requires `zlib` and `pthread` support when building.

## Project Summaries

### RAID Sector Mapper

This program reads a RAID configuration from standard input and writes a formatted mapping of RAID stripes to underlying disk sectors. It supports striping, mirroring, dedicated parity, and rotating parity layouts, making it a good example of translating storage concepts into exact, testable C code.

Highlights:

- Supports RAID `0`, `01`, `10`, `4`, and `5`
- Validates configuration constraints before generating output
- Uses helper functions and an enum-based model instead of keeping all logic inside `main`
- Produces deterministic tab-separated output that matches assignment-style grading requirements

See: [projects/raid-sector-mapper](./projects/raid-sector-mapper)

### Text ZIP Compressor

This project compresses a directory of `.txt` files into a single archive while preserving lexicographical file order. The implementation uses a bounded work queue and a pool of worker threads to compress files in parallel, while coordinating ordered output so correctness is preserved even under concurrency.

Highlights:

- Uses `pthreads` for parallel compression
- Implements producer-consumer coordination with mutexes and condition variables
- Preserves archive ordering despite out-of-order worker completion
- Uses `zlib` for compression and standard POSIX APIs for file discovery and sizing

See: [projects/text-zip-compressor](./projects/text-zip-compressor)

## Repository Layout

```text
projects/
  raid-sector-mapper/
    main.c
    Makefile
    README.md
  text-zip-compressor/
    main.c
    Makefile
    README.md
    src/
      serial.c
      serial.h
```

## Why These Projects Are Good Portfolio Material

- They solve concrete systems problems instead of only algorithm exercises
- They show comfort with memory management, file formats, and synchronization primitives
- They are small enough to review quickly, but substantial enough to discuss in interviews
- They give a good foundation for future additions like schedulers, shells, allocators, or file-system tools

## Resume-Ready Summary

```text
Built C operating systems projects covering RAID sector mapping and multithreaded text compression, using file I/O, pthread synchronization, and storage-oriented data layout logic.
```
