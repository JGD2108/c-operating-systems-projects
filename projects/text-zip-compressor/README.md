# Text ZIP Compressor in C

This project accelerates a text compression tool by processing input files in parallel with `pthreads` while preserving lexicographical output order. It scans a directory of `.txt` files, compresses them with `zlib`, and writes a single archive named `text.tzip`.

The original assignment restricted student edits to `serial.c` and `serial.h`. For portfolio use, this folder also includes a thin `main.c` and `Makefile` so the project can be built and run on its own.

## Technical Highlights

- Uses a bounded producer-consumer job queue for file compression work
- Scales worker count to available CPU cores while respecting the assignment's thread cap
- Preserves deterministic archive ordering even when files are compressed in parallel
- Uses mutexes and condition variables to coordinate worker completion and ordered writes
- Integrates `zlib` for compression and standard POSIX file APIs for file discovery and sizing

## Architecture

1. The program scans the input directory and collects `.txt` files.
2. Filenames are sorted lexicographically to match the required archive order.
3. The main thread pushes compression jobs into a shared queue.
4. Worker threads compress files in parallel into per-file result buffers.
5. The writer path emits compressed records in sorted order to `text.tzip`.

## Build

```bash
make
```

Manual build:

```bash
gcc -std=c11 -Wall -Wextra -Wpedantic -O2 main.c src/serial.c -pthread -lz -o tzip
```

## Usage

```bash
./tzip <directory-with-txt-files>
```

Example:

```bash
./tzip sample-data
```

This writes `text.tzip` in the current working directory.

## Notes

- This was originally a group systems programming assignment.
- The portfolio version keeps the threaded compression implementation and adds minimal standalone scaffolding for easier review on GitHub.
- The repository omits student ID numbers from public-facing project comments for privacy.

## Resume-Friendly Summary

```text
Built a multithreaded text compressor in C using pthreads and zlib, implementing a producer-consumer pipeline with ordered output to preserve lexicographical archive layout.
```
