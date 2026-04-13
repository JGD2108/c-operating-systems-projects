/* Portfolio version of a group systems programming project.
 * Parallel compressor using pthreads (Producer + Worker Pool + Writer).
 * - Scans a directory for .txt files, sorts lexicographically,
 * - Compresses each file with zlib (level 9) in parallel,
 * - Writes a single archive 'text.tzip' containing records:
 *     [int32 compressed_size][compressed_bytes]
 * Order of records strictly follows the sorted filename order.
 */

#include "serial.h"

#include <assert.h>    // assert()
#include <dirent.h>    // directory APIs: opendir(), readdir(), closedir()
#include <errno.h>     // errno for error diagnostics (optional)
#include <limits.h>    // INT_MAX
#include <pthread.h>   // threads, mutexes, condition variables
#include <stdio.h>     // FILE*, fopen/fread/fwrite/fclose, printf
#include <stdlib.h>    // malloc/free/realloc/calloc, qsort
#include <string.h>    // strlen/strcmp/strdup/memcpy/memset
#include <zlib.h>      // zlib compression (deflateInit/deflate/deflateEnd)
#include <sys/stat.h>  // fstat() to get file size
#include <unistd.h>    // fileno()

/* Forward declaration to avoid implicit function warning/error */
static int cpu_count(void);

/* =========================
   Tunables & configuration
   =========================
   These constants let us tweak performance without changing logic.
*/
#define IN_CHUNK        (64 * 1024)  /* 64 KiB input chunk (fallback streaming) */
#define OUT_INIT        (64 * 1024)  /* initial output buffer for fallback path */
#define QUEUE_CAPACITY  64           /* ring buffer size for jobs */
#define DEFAULT_WORKERS 8            /* default worker threads */
#define ZLEVEL          9            /* zlib compression level (max) */

/* =========================
   Small helpers
   ========================= */

/* Returns 1 if name ends with ".txt", otherwise 0. */
static int str_ends_with_txt(const char *name) {
    size_t len = strlen(name);                                       // length of the string
    return (len >= 4) && (strcmp(name + len - 4, ".txt") == 0);      // compare last 4 chars
}

/* qsort comparator for char* pointers (lexicographic order). */
static int cmp_strptr(const void *a, const void *b) {
    const char * const *sa = (const char * const *)a;  // cast to pointer-to-cstring
    const char * const *sb = (const char * const *)b;
    return strcmp(*sa, *sb);                           // ascending order
}

/* Join directory + "/" + filename into a newly malloc'd string.
 * Caller must free the returned pointer.
 *
 * Note: Uses '/' as separator. This also works with many C runtimes on Windows.
 * If needed for Win32-only APIs, replace '/' with '\\'.
 */
static char *join_path(const char *dir, const char *name) {
    size_t ld = strlen(dir), ln = strlen(name);                   // lengths
    char *full = (char *)malloc(ld + 1 + ln + 1);                 // dir + '/' + name + '\0'
    if (!full) return NULL;                                       // OOM
    memcpy(full, dir, ld);                                        // copy dir
    full[ld] = '/';                                               // add separator
    memcpy(full + ld + 1, name, ln + 1);                          // copy name + null
    return full;                                                  // caller owns memory
}

/* Allocate a C11-friendly duplicate of a string without relying on strdup(). */
static char *dup_string(const char *src) {
    size_t len = strlen(src) + 1;
    char *copy = (char *)malloc(len);
    if (!copy) return NULL;
    memcpy(copy, src, len);
    return copy;
}

/* =========================
   Job queue (bounded ring)
   =========================
   Producer (main thread) pushes jobs into a fixed-size ring buffer.
   Multiple workers pop jobs. We use a mutex + 2 condition variables:
   - not_full:  wait here when queue is full (producer blocks)
   - not_empty: wait here when queue is empty (workers block)

   'closed' is set when no more jobs will be added (so workers can exit).
*/

struct Job {
    int index;      /* file index in sorted order, used to preserve write order */
    char *path;     /* malloc'd full path (ownership moves to worker) */
};

struct JobQueue {
    struct Job *buf;            /* circular buffer storage */
    int cap, head, tail, count; /* ring metadata */
    int closed;                 /* producer closed flag */
    pthread_mutex_t m;          /* protects all fields above */
    pthread_cond_t not_empty;   /* workers wait when queue is empty */
    pthread_cond_t not_full;    /* producer waits when queue is full */
};

/* Initialize a queue with capacity cap. Returns 0 on success, -1 on failure. */
static int jq_init(struct JobQueue *q, int cap) {
    q->buf = (struct Job *)malloc(sizeof(struct Job) * cap);  // allocate ring storage
    if (!q->buf) return -1;
    q->cap = cap; q->head = q->tail = q->count = 0; q->closed = 0; // start empty and open
    if (pthread_mutex_init(&q->m, NULL)) return -1;                 // init mutex
    if (pthread_cond_init(&q->not_empty, NULL)) return -1;          // init condvars
    if (pthread_cond_init(&q->not_full, NULL)) return -1;
    return 0;
}

/* Close the queue: no more pushes; wake up any waiting poppers. */
static void jq_close(struct JobQueue *q) {
    pthread_mutex_lock(&q->m);              // lock to modify state
    q->closed = 1;                          // flip the closed flag
    pthread_cond_broadcast(&q->not_empty);  // wake all workers so they can exit if empty
    pthread_mutex_unlock(&q->m);
}

/* Destroy queue resources (does not free any Job content). */
static void jq_destroy(struct JobQueue *q) {
    free(q->buf);                            // free ring buffer storage
    pthread_mutex_destroy(&q->m);            // destroy sync primitives
    pthread_cond_destroy(&q->not_empty);
    pthread_cond_destroy(&q->not_full);
}

/* Push a job into the queue. Blocks if full. Returns 0 on success, -1 if closed. */
static int jq_push(struct JobQueue *q, struct Job j) {
    pthread_mutex_lock(&q->m);                          // enter critical section
    while (q->count == q->cap && !q->closed) {          // while full and not closed
        pthread_cond_wait(&q->not_full, &q->m);         // wait for space
    }
    if (q->closed) {                                    // if closed, reject push
        pthread_mutex_unlock(&q->m);
        return -1;
    }
    q->buf[q->tail] = j;                                // write at tail
    q->tail = (q->tail + 1) % q->cap;                   // advance tail (wrap-around)
    q->count++;                                         // one more item
    pthread_cond_signal(&q->not_empty);                 // wake one worker
    pthread_mutex_unlock(&q->m);                        // leave critical section
    return 0;
}

/* Pop a job from the queue. Blocks if empty (until closed).
 * Returns 1 if a job was popped, 0 if queue is empty AND closed.
 */
static int jq_pop(struct JobQueue *q, struct Job *out) {
    pthread_mutex_lock(&q->m);                          // enter critical section
    while (q->count == 0 && !q->closed) {               // empty but not closed -> wait
        pthread_cond_wait(&q->not_empty, &q->m);
    }
    if (q->count == 0 && q->closed) {                   // empty and closed -> no more jobs
        pthread_mutex_unlock(&q->m);
        return 0;
    }
    *out = q->buf[q->head];                             // read at head
    q->head = (q->head + 1) % q->cap;                   // advance head (wrap-around)
    q->count--;                                         // one fewer item
    pthread_cond_signal(&q->not_full);                  // wake producer (space available)
    pthread_mutex_unlock(&q->m);                        // leave
    return 1;
}

/* =========================
   Results / Writer
   =========================
   Each file's compressed output is stored in results[i].
   The writer thread waits until results[i] is ready, then writes it,
   in strictly increasing index order (i = 0..nfiles-1).
*/

struct Result {
    unsigned char *data;    /* compressed bytes (malloc'd buffer; worker fills) */
    size_t size;            /* compressed size in bytes */
    size_t orig_size;       /* original input size in bytes (for stats) */
    int ready;              /* 0 = not ready, 1 = ready for writer */
};

struct WriterState {
    FILE *out;              /* output archive file ("text.tzip") */
    int next_to_write;      /* next index the writer is waiting for */
    pthread_mutex_t m;      /* protects next_to_write and condition waiting */
    pthread_cond_t can_write;
    struct Result *results; /* shared results array produced by workers */
    int nfiles;             /* total number of files to write */
};

/* =========================
   zlib: compress one file
   =========================
   Try a fast path:
   - Get full file size via fstat()
   - Read entire file into memory once
   - Allocate output buffer using compressBound()
   - Deflate with Z_FINISH in one go
   If that isn't available or fails, fall back to streaming.
*/

/* Compress the file at 'path' into a new malloc'd buffer.
 * out_buf/out_size receive the compressed data/size; orig_size is the input size.
 * Return 0 on success, -1 on failure. Caller must free(*out_buf) on success.
 */
static int compress_file_to_buffer(const char *path,
                                   unsigned char **out_buf,
                                   size_t *out_size,
                                   size_t *orig_size)
{
    *out_buf = NULL; *out_size = 0; *orig_size = 0;          // sane defaults

    FILE *fin = fopen(path, "rb");                           // open for reading binary
    if (!fin) return -1;                                     // file open failed

    /* Try fast one-shot path if we can stat the file size. */
    int fd = fileno(fin);                                    // get OS file descriptor
    struct stat st;
    if (fd >= 0 && fstat(fd, &st) == 0 && st.st_size >= 0) { // stat succeeded
        size_t in_size = (size_t)st.st_size;                 // total size
        *orig_size = in_size;                                 // record original size

        /* For zero-length files, in_all stays NULL (zlib handles it). */
        unsigned char *in_all = NULL;
        if (in_size > 0) {
            in_all = (unsigned char *)malloc(in_size);       // allocate input buffer
            if (!in_all) { fclose(fin); return -1; }         // OOM
            size_t nread = fread(in_all, 1, in_size, fin);   // read entire file
            if (nread != in_size) {                          // short read or error
                free(in_all); fclose(fin); return -1;
            }
        } else {
            /* Nothing to read; compressing empty input produces a small stream. */
        }

        /* Allocate worst-case output capacity (guarantees Z_FINISH fits). */
        uLongf out_cap = compressBound((uLong)in_size);      // upper bound for deflate
        unsigned char *out = (unsigned char *)malloc(out_cap);
        if (!out) { free(in_all); fclose(fin); return -1; }  // OOM

        z_stream strm; memset(&strm, 0, sizeof(strm));       // zero-init z_stream
        if (deflateInit(&strm, ZLEVEL) != Z_OK) {            // init compressor
            free(out); free(in_all); fclose(fin); return -1;
        }

        /* One-shot deflate: all input at once, output into pre-allocated buffer. */
        strm.next_in  = in_all;                               // may be NULL if in_size==0
        strm.avail_in = (uInt)in_size;                        // total input bytes
        strm.next_out = out;                                  // output buffer
        strm.avail_out = out_cap;                             // available output space

        int ret = deflate(&strm, Z_FINISH);                   // finish in one call
        if (ret != Z_STREAM_END) {                            // should end cleanly
            deflateEnd(&strm); free(out); free(in_all); fclose(fin); return -1;
        }
        *out_size = (size_t)(out_cap - strm.avail_out);       // bytes actually produced
        *out_buf = out;                                       // hand buffer to caller

        deflateEnd(&strm);                                    // cleanup zlib
        free(in_all);                                         // free input copy
        fclose(fin);                                          // close file
        return 0;                                             // success
    }

    /* ---- Fallback: streaming path (incremental compression) ----
     * We read in chunks and grow the output buffer as needed.
     */
    z_stream strm;
    memset(&strm, 0, sizeof(strm));
    int ret = deflateInit(&strm, ZLEVEL);
    if (ret != Z_OK) { fclose(fin); return -1; }              // zlib init failed

    unsigned char *out = (unsigned char *)malloc(OUT_INIT);   // start with 64 KiB
    if (!out) { deflateEnd(&strm); fclose(fin); return -1; }  // OOM
    size_t out_cap = OUT_INIT, out_len = 0;                   // track capacity and used size

    unsigned char in[IN_CHUNK];                               // stack buffer for input chunks
    for (;;) {
        size_t n = fread(in, 1, IN_CHUNK, fin);               // read next chunk
        if (n == 0) {
            if (ferror(fin)) {                                // I/O error while reading
                free(out); deflateEnd(&strm); fclose(fin); return -1;
            }
            break;                                            // EOF reached
        }
        *orig_size += n;                                      // accumulate original size
        strm.next_in = in; strm.avail_in = (uInt)n;           // feed chunk to zlib
        while (strm.avail_in > 0) {                           // compress until chunk consumed
            if (out_len == out_cap) {                         // need more space -> grow
                size_t new_cap = out_cap * 2;                 // double capacity
                unsigned char *tmp = (unsigned char *)realloc(out, new_cap);
                if (!tmp) { free(out); deflateEnd(&strm); fclose(fin); return -1; }
                out = tmp; out_cap = new_cap;                 // adopt bigger buffer
            }
            strm.next_out = out + out_len;                    // write after current end
            strm.avail_out = (uInt)(out_cap - out_len);       // free space remaining
            ret = deflate(&strm, Z_NO_FLUSH);                 // normal compress step
            if (ret != Z_OK) {                                // unexpected zlib error
                free(out); deflateEnd(&strm); fclose(fin); return -1;
            }
            out_len = out_cap - strm.avail_out;               // update used length
        }
    }

    /* Finish compression: keep calling until zlib signals stream end. */
    for (;;) {
        if (out_len == out_cap) {                             // ensure room to flush
            size_t new_cap = out_cap * 2;
            unsigned char *tmp = (unsigned char *)realloc(out, new_cap);
            if (!tmp) { free(out); deflateEnd(&strm); fclose(fin); return -1; }
            out = tmp; out_cap = new_cap;
        }
        strm.next_out = out + out_len;                        // continue writing at end
        strm.avail_out = (uInt)(out_cap - out_len);
        ret = deflate(&strm, Z_FINISH);                       // ask zlib to finish
        if (ret != Z_OK && ret != Z_STREAM_END) {             // error state
            free(out); deflateEnd(&strm); fclose(fin); return -1;
        }
        out_len = out_cap - strm.avail_out;                   // update used length
        if (ret == Z_STREAM_END) break;                       // finished successfully
    }
    deflateEnd(&strm);                                        // cleanup zlib
    fclose(fin);                                              // close input file
    *out_buf = out; *out_size = out_len;                      // output to caller
    return 0;                                                 // success
}

/* =========================
   Thread contexts
   =========================
   Each worker thread gets a pointer to shared state so it can:
   - pop jobs from the queue,
   - store its result in the results array,
   - signal the writer if it just completed the next file needed.
*/

struct ThreadCtx {
    struct JobQueue *queue;        /* shared job queue */
    struct WriterState *writer;    /* writer state for signaling order */
    struct Result *results;        /* shared results array */
};

/* Worker thread main function:
 * - Pop a job
 * - Compress the file
 * - Store result into results[job.index]
 * - Signal the writer if this unblocks the next index
 */
static void *worker_thread(void *arg) {
    struct ThreadCtx *ctx = (struct ThreadCtx *)arg;  // shared context
    struct Job job;                                   // local job holder

    while (jq_pop(ctx->queue, &job)) {                // 1 = got job, 0 = queue closed+empty
        unsigned char *buf = NULL;                    // will hold compressed bytes
        size_t comp_size = 0, orig_size = 0;          // sizes for metrics and writing
        int ok = compress_file_to_buffer(job.path, &buf, &comp_size, &orig_size);
        free(job.path);                               // worker owns and frees job.path

        if (ok != 0) {                                // on failure, publish empty result
            buf = NULL; comp_size = 0; orig_size = 0;
        }

        /* Publish results for this index.
         * No lock needed here because each index is written exactly once by its worker.
         */
        ctx->results[job.index].data = buf;
        ctx->results[job.index].size = comp_size;
        ctx->results[job.index].orig_size = orig_size;
        ctx->results[job.index].ready = 1;            // mark ready for writer

        /* If writer is waiting for this exact index, nudge it. */
        pthread_mutex_lock(&ctx->writer->m);
        if (job.index == ctx->writer->next_to_write) {
            pthread_cond_signal(&ctx->writer->can_write);  // wake writer to progress
        }
        pthread_mutex_unlock(&ctx->writer->m);
    }
    return NULL;                                       // thread exits when queue is closed+empty
}

/* =========================
   Public API
   =========================
   compress_directory:
   - Scan 'directory_name' for *.txt files
   - Sort by filename (lexicographically)
   - Spawn worker threads
   - Enqueue each file as a job with its sorted index
   - Main thread writes results in sorted order into "text.tzip"
   - Print compression rate at the end
*/
void compress_directory(char *directory_name) {
    DIR *d = opendir(directory_name);                  // open the directory
    if (d == NULL) {
        printf("An error has occurred\n");
        return;
    }

    int cap = 32;
    char **files = (char **)malloc((size_t)cap * sizeof(char *));
    if (!files) { closedir(d); return; }
    int nfiles = 0;

    struct dirent *dir;
    while ((dir = readdir(d)) != NULL) {
        const char *name = dir->d_name;
        if (!str_ends_with_txt(name)) continue;
        if (nfiles == cap) {
            int ncap = cap * 2;
            char **tmp = (char **)realloc(files, (size_t)ncap * sizeof(char *));
            if (!tmp) {
                for (int i=0;i<nfiles;i++) free(files[i]);
                free(files);
                closedir(d);
                return;
            }
            files = tmp; cap = ncap;
        }
        files[nfiles] = dup_string(name);
        if (!files[nfiles]) {
            for (int i=0;i<nfiles;i++) free(files[i]);
            free(files);
            closedir(d);
            return;
        }
        nfiles++;
    }
    closedir(d);

    if (nfiles == 0) {
        FILE *f_out = fopen("text.tzip", "wb");
        if (f_out) fclose(f_out);
        printf("Compression rate: 0.00%%\n");
        free(files);
        return;
    }

    qsort(files, nfiles, sizeof(char *), cmp_strptr);

    char **paths = (char **)malloc((size_t)nfiles * sizeof(char *));
    if (!paths) {
        for (int i=0;i<nfiles;i++) free(files[i]);
        free(files);
        return;
    }
    for (int i = 0; i < nfiles; i++) {
        paths[i] = join_path(directory_name, files[i]);
        if (!paths[i]) {
            for (int k=0;k<=i;k++) free(paths[k]);
            for (int k=0;k<nfiles;k++) free(files[k]);
            free(paths);
            free(files);
            return;
        }
    }

    FILE *f_out = fopen("text.tzip", "wb");
    if (!f_out) {
        for (int i=0;i<nfiles;i++){ free(paths[i]); free(files[i]); }
        free(paths); free(files);
        return;
    }

    struct Result *results = (struct Result *)calloc((size_t)nfiles, sizeof(struct Result));
    if (!results) {
        fclose(f_out);
        for (int i=0;i<nfiles;i++){ free(paths[i]); free(files[i]); }
        free(paths); free(files);
        return;
    }

    struct WriterState writer;
    writer.out = f_out; writer.next_to_write = 0;
    writer.results = results; writer.nfiles = nfiles;
    pthread_mutex_init(&writer.m, NULL);
    pthread_cond_init(&writer.can_write, NULL);

    struct JobQueue queue;
    if (jq_init(&queue, QUEUE_CAPACITY) != 0) {
        fclose(f_out);
        for (int i=0;i<nfiles;i++){ free(paths[i]); free(files[i]); }
        free(paths); free(files); free(results);
        return;
    }

    /* Adaptive workers: limit by files, CPU cores, and global thread cap (<=20 total). */
    int cores = cpu_count();
    int max_workers = 20 - 1;                 // main thread only (writer thread removed)
    int workers = DEFAULT_WORKERS;
    if (workers > cores) workers = cores;
    if (workers > nfiles) workers = nfiles;
    if (workers > max_workers) workers = max_workers;
    if (workers < 1) workers = 1;

    struct ThreadCtx ctx; ctx.queue = &queue; ctx.writer = &writer; ctx.results = results;

    pthread_t *w_tids = (pthread_t *)malloc((size_t)workers * sizeof(pthread_t));
    if (!w_tids) {
        jq_close(&queue);
        fclose(f_out);
        for (int i=0;i<nfiles;i++){ free(paths[i]); free(files[i]); }
        free(paths); free(files); free(results);
        pthread_mutex_destroy(&writer.m);
        pthread_cond_destroy(&writer.can_write);
        jq_destroy(&queue);
        return;
    }
    for (int i = 0; i < workers; i++) {
        pthread_create(&w_tids[i], NULL, worker_thread, &ctx);
    }

    for (int i = 0; i < nfiles; i++) {
        struct Job j; j.index = i; j.path = paths[i];
        jq_push(&queue, j);
    }
    jq_close(&queue);

    /* Main thread acts as writer (removes extra thread + context switches). */
    for (int i = 0; i < nfiles; i++) {
        pthread_mutex_lock(&writer.m);
        while (!results[i].ready) {
            pthread_cond_wait(&writer.can_write, &writer.m);
        }
        pthread_mutex_unlock(&writer.m);

        size_t comp_size = results[i].size;
        if (comp_size > (size_t)INT_MAX) {
            free(results[i].data);
        } else {
            int nbytes_zipped = (int)comp_size;
            fwrite(&nbytes_zipped, sizeof(int), 1, f_out);
            if (nbytes_zipped > 0) {
                fwrite(results[i].data, 1, (size_t)nbytes_zipped, f_out);
                free(results[i].data);
                results[i].data = NULL;
            }
        }

        pthread_mutex_lock(&writer.m);
        writer.next_to_write++;
        pthread_cond_broadcast(&writer.can_write);
        pthread_mutex_unlock(&writer.m);
    }

    /* Join workers after writing completes (they may still be finishing later indexes). */
    for (int i = 0; i < workers; i++) pthread_join(w_tids[i], NULL);
    free(w_tids);

    size_t total_in = 0, total_out = 0;
    for (int i = 0; i < nfiles; i++) {
        total_in += results[i].orig_size;
        total_out += results[i].size;
    }
    if (total_in == 0) {
        printf("Compression rate: 0.00%%\n");
    } else {
        double rate = 100.0 * ((double)((long long)total_in - (long long)total_out) / (double)total_in);
        printf("Compression rate: %.2lf%%\n", rate);
    }

    fclose(f_out);
    for (int i=0;i<nfiles;i++) free(files[i]);
    free(files);
    free(paths);
    for (int i=0;i<nfiles;i++) free(results[i].data);
    free(results);
    pthread_mutex_destroy(&writer.m);
    pthread_cond_destroy(&writer.can_write);
    jq_destroy(&queue);
}

/* Helper: get (clamped) number of online CPUs for adaptive worker sizing. */
static int cpu_count(void) {
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    if (n < 1) return 1;
    if (n > 19) n = 19;  // clamp to max useful workers (since main thread makes 20)
    return (int)n;
}
