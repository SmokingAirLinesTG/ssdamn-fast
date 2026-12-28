// How fast one or two SSDs hand over whole experts: tells whether a second drive is worth its space (docs/fast-mode.md).
//
//   cc -O2 -pthread tools/fast_bench/drive_latency.c -o drive_latency
//   ./drive_latency FILE_A [FILE_B]        two large files (over 1 GB), one on each drive, for example the pack and any other
//
// Reads 8.25 MiB, the size of a DeepSeek-V4.1-Flash UD-IQ1_M expert, at random places around the file cache with 32 threads in
// pieces of 1 MiB, as the engine does. With two files every other piece comes from the second. Reads only, writes nothing.
#define _GNU_SOURCE
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

enum { THREADS = 32, MOST = 3 };
#define EXPERT (8448L << 10)
#define PIECE (1L << 20)
#define SLOT (EXPERT + PIECE)
#define PIECES ((EXPERT + PIECE - 1) / PIECE)

static int fd[2], files, total;
static off_t at[MOST][2];
static uint8_t* buffer;
static atomic_int next_piece;
static atomic_bool stop;
static pthread_barrier_t begin, end;

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static void* reader(void* unused) {
    for (;;) {
        pthread_barrier_wait(&begin);
        if (stop) return unused;
        for (int i; (i = atomic_fetch_add(&next_piece, 1)) < total;) {
            const int expert = i / PIECES, f = files == 2 ? i & 1 : 0;
            const long from = i % PIECES * PIECE, n = from + PIECE > EXPERT ? EXPERT - from : PIECE;
            if (pread(fd[f], buffer + expert * SLOT + from, n, at[expert][f] + from) != n) { perror("read"); exit(1); }
        }
        pthread_barrier_wait(&end);
    }
}

static int by_value(const void* a, const void* b) {
    const double x = *(const double*) a, y = *(const double*) b;
    return (x > y) - (x < y);
}

int main(int argc, char** argv) {
    if (argc < 2 || argc > 3) { fprintf(stderr, "drive_latency FILE_A [FILE_B]\n"); return 1; }
    const char* env = getenv("ROUNDS");
    const int rounds = env && atoi(env) > 0 ? atoi(env) : 300;
    off_t size[2];
    files = argc - 1;
    for (int f = 0; f < files; ++f) {
        fd[f] = open(argv[1 + f], O_RDONLY | O_DIRECT);
        if (fd[f] < 0) { perror(argv[1 + f]); return 1; }
        size[f] = lseek(fd[f], 0, SEEK_END);
        if (size[f] < 1L << 30) { fprintf(stderr, "%s: smaller than 1 GB\n", argv[1 + f]); return 1; }
    }
    if (posix_memalign((void**) &buffer, 4096, MOST * SLOT)) return 1;
    pthread_barrier_init(&begin, NULL, THREADS + 1);
    pthread_barrier_init(&end, NULL, THREADS + 1);
    pthread_t thread[THREADS];
    for (int i = 0; i < THREADS; ++i) pthread_create(&thread[i], NULL, reader, NULL);
    double* ms = malloc(rounds * sizeof *ms);
    srand48(time(NULL) ^ getpid());
    for (int experts = 1; experts <= MOST; experts += 2) {
        double sum = 0;
        for (int r = 0; r < rounds; ++r) {
            for (int e = 0; e < experts; ++e)
                for (int f = 0; f < files; ++f) at[e][f] = (off_t) (drand48() * (size[f] - EXPERT - 4096)) / 4096 * 4096;
            total = experts * PIECES;
            next_piece = 0;
            const double t0 = now_ms();
            pthread_barrier_wait(&begin);
            pthread_barrier_wait(&end);
            sum += ms[r] = now_ms() - t0;
        }
        qsort(ms, rounds, sizeof *ms, by_value);
        printf("%s, %d expert%s at once: median %.2f ms, 90%% under %.2f ms, %.2f GB/s\n", files == 2 ? "both files" : "one file",
               experts, experts > 1 ? "s" : "", ms[rounds / 2], ms[rounds * 9 / 10], (double) EXPERT * experts * rounds / sum / 1e6);
    }
    stop = 1;
    pthread_barrier_wait(&begin);
    for (int i = 0; i < THREADS; ++i) pthread_join(thread[i], NULL);
    return 0;
}
