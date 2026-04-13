# RAID Sector Mapper in C

This project maps logical RAID stripes to the physical sector positions on the disks that make up the array. It supports RAID `0`, `01`, `10`, `4`, and `5`, reads its configuration from standard input, and writes the mapping table to an output file.

The original version was written for a systems programming assignment and then refactored into a cleaner portfolio project to better demonstrate core C skills: input parsing, file I/O, arithmetic mapping logic, validation, modular design, and attention to output formatting.

## Technical Highlights

- Implements five RAID layouts with dedicated mapping logic for striping, mirroring, and parity rotation
- Uses a structured `RaidConfig` model and `enum`-based dispatch instead of keeping all logic inside `main`
- Validates assignment constraints before generating output
- Builds cleanly with modern GCC warning flags
- Produces deterministic tab-separated output that matches the required grading format

## Supported RAID Levels

- `RAID 0`: Chunked striping across all disks
- `RAID 01`: Striped groups mirrored across the second half of the disks
- `RAID 10`: Mirrored disk pairs striped together
- `RAID 4`: Dedicated parity on the last disk
- `RAID 5`: Rotating parity using left-symmetric placement

## Build

```bash
make
```

Manual build:

```bash
gcc -std=c11 -Wall -Wextra -Wpedantic -O2 main.c -o raid
```

## Usage

The program reads one line from standard input:

```text
T N C S output_filename
```

Where:

- `T` is the RAID level: `0`, `01`, `10`, `4`, or `5`
- `N` is the number of disks
- `C` is the chunk size in sectors
- `S` is the number of sectors per disk
- `output_filename` is the file where the stripe map will be written

Example:

```bash
echo "5 4 1 6 raid5.txt" | ./raid
cat raid5.txt
```

## Example Output

For input:

```text
5 4 1 6 raid5.txt
```

The generated file contains:

```text
	Disk0	Disk1	Disk2	Disk3
Stripe0	0	1	2	P
Stripe1	4	5	P	3
Stripe2	8	P	6	7
Stripe3	P	9	10	11
Stripe4	12	13	14	P
Stripe5	16	17	P	15
```

## Why This Is a Good C Portfolio Project

- It translates a storage systems concept into working code with exact formatting constraints
- It shows comfort with low-level reasoning, integer arithmetic, and edge-case handling
- It demonstrates clean procedural decomposition in C without hiding the core logic behind unnecessary abstractions

## File Layout

- [main.c](./main.c): RAID parsing, validation, and sector-mapping logic
- [Makefile](./Makefile): Reproducible build commands

## Resume-Friendly Summary

If you want a concise project description for your resume, you could adapt this:

```text
Built a C program that maps logical RAID stripes to physical disk sectors for RAID 0/01/10/4/5, implementing striping, mirroring, and parity rotation logic with validated file-based output.
```
