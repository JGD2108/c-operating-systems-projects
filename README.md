# C Systems Programming Projects

This repository collects a pair of C projects built around systems programming ideas: storage layout mapping, file I/O, concurrency, and compression. The goal is to present coursework in a cleaner GitHub format that is easier to browse, explain, and reuse as portfolio material.

## Projects

### [RAID Sector Mapper](./projects/raid-sector-mapper)

Maps logical RAID stripes to physical disk sectors for RAID `0`, `01`, `10`, `4`, and `5`.

- Focus areas: input parsing, file output, integer mapping logic, validation
- Best for demonstrating: clean procedural C, exact output formatting, storage concepts

### [Text ZIP Compressor](./projects/text-zip-compressor)

Compresses a directory of `.txt` files into a single archive using a pthread-based worker pool and ordered output.

- Focus areas: multithreading, synchronization, producer-consumer design, zlib integration
- Best for demonstrating: concurrency in C, performance-oriented design, systems-level file processing

## Repo Structure

```text
projects/
  raid-sector-mapper/
  text-zip-compressor/
```

## Why This Repo Works for a Resume

- Shows both single-threaded and multithreaded C programming
- Covers practical systems topics instead of only toy algorithms
- Demonstrates comfort with Linux-oriented tooling, file formats, and low-level reasoning
- Presents school assignments in a way that is understandable to recruiters and hiring managers

## Suggested GitHub Repo Names

- `c-systems-programming-projects`
- `c-storage-and-concurrency-projects`
- `c-operating-systems-projects`

`c-systems-programming-projects` is the strongest default because it is broad enough to grow if you add more projects later.

## Resume Summary

If you want a single resume line for the whole repo:

```text
Built C systems programming projects covering RAID sector mapping and multithreaded text compression, using file I/O, pthread synchronization, and storage-oriented data layout logic.
```
