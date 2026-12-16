// Linux x86-64. Оценка частоты и границ сдвига двух TSC без записи в MSR.
#define _GNU_SOURCE
#include <cpuid.h>
#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

enum { ROUNDS = 10000 };
static atomic_uint request, reply;
static uint64_t stamp;

static void check(int error, const char *what) {
    if (error) {
        errno = error;
        perror(what);
        exit(EXIT_FAILURE);
    }
}

static void pin(int cpu) {
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    check(pthread_setaffinity_np(pthread_self(), sizeof set, &set), "affinity");
}

static inline uint64_t ticks(void) {
    unsigned lo, hi;
    __asm__ volatile("rdtscp\n\tlfence" : "=a"(lo), "=d"(hi) : : "rcx", "memory");
    return ((uint64_t)hi << 32) | lo;
}

static uint64_t nanoseconds(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC_RAW, &t)) check(errno, "clock_gettime");
    return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

static void estimate(int cpu) {
    pin(cpu);
    uint64_t t0 = nanoseconds();
    uint64_t a = ticks();
    struct timespec delay = {.tv_nsec = 100000000};
    while (nanosleep(&delay, &delay))
        if (errno != EINTR) check(errno, "nanosleep");
    uint64_t b = ticks();
    uint64_t t1 = nanoseconds();
    printf("CPU %d: %.3f MHz\n", cpu, (b - a) * 1000.0 / (t1 - t0));
}

static void *responder(void *arg) {
    pin(*(int *)arg);
    for (unsigned i = 1; i <= ROUNDS; ++i) {
        while (atomic_load(&request) != i) __builtin_ia32_pause();
        stamp = ticks();
        atomic_store(&reply, i);
    }
    return NULL;
}

int main(void) {
    unsigned a, b, c, d;
    if (!__get_cpuid(0x80000001, &a, &b, &c, &d) || !(d & (1u << 27))) {
        puts("RDTSCP unavailable, skipping");
        return 0;
    }
    int invariant = __get_cpuid(0x80000007, &a, &b, &c, &d) && (d & (1u << 8));
    int adjust = __get_cpuid_count(7, 0, &a, &b, &c, &d) && (b & (1u << 1));
    printf("Invariant TSC = %d, TSC_ADJUST = %d\n", invariant, adjust);

    cpu_set_t allowed;
    check(pthread_getaffinity_np(pthread_self(), sizeof allowed, &allowed), "affinity");
    int first = 0, last = CPU_SETSIZE - 1;
    while (!CPU_ISSET(first, &allowed)) ++first;
    while (!CPU_ISSET(last, &allowed)) --last;
    estimate(first);
    if (last == first) {
        puts("Only one CPU available, skipping offset test");
        return 0;
    }
    estimate(last);
    pin(first);
    pthread_t thread;
    check(pthread_create(&thread, NULL, responder, &last), "pthread_create");
    uint64_t best = UINT64_MAX;
    int64_t lower = 0, upper = 0;
    for (unsigned i = 1; i <= ROUNDS; ++i) {
        uint64_t a0 = ticks();
        atomic_store(&request, i);
        while (atomic_load(&reply) != i) __builtin_ia32_pause();
        uint64_t a1 = ticks();
        // Момент чтения на B лежит внутри [a0, a1] по шкале A.
        if (a1 - a0 < best) {
            best = a1 - a0;
            lower = (int64_t)(stamp - a1);
            upper = (int64_t)(stamp - a0);
        }
    }
    check(pthread_join(thread, NULL), "pthread_join");
    printf("CPU %d - CPU %d: [%" PRId64 ", %" PRId64 "] ticks, RTT = %" PRIu64 "\n",
           last, first, lower, upper, best);
}
