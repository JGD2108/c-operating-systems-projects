#ifndef SERIAL_H
#define SERIAL_H

/* Portfolio version of a group systems programming project.
 * Parallel compressor using pthreads. Scans a directory for .txt files,
 * sorts them lexicographically, compresses them in parallel with zlib, and
 * writes a single archive 'text.tzip' with records:
 *   [int32 compressed_size][compressed_bytes]
 */

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Compress all .txt files found under `directory_name` into the archive
 */
void compress_directory(char *directory_name);

#ifdef __cplusplus
}
#endif

#endif /* SERIAL_H */
