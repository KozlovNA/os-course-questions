// Проверка FIFO на трёх блокировках. В самих блокировках используем seq_cst.
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <immintrin.h>

enum { THREADS = 4, ROUNDS = 10000 };
enum algorithm { TICKET, MCS, CLH };

static atomic_uint next_ticket, serving;

struct mcs_node {
    _Alignas(64) atomic_bool waiting;
    _Atomic(struct mcs_node *) next;
};
static _Atomic(struct mcs_node *) mcs_tail;

struct clh_node {
    _Alignas(64) atomic_bool waiting;
};
// Узлы живут до конца теста, даже если выделивший их поток уже вышел.
static struct clh_node nodes[THREADS + 2];
static _Atomic(struct clh_node *) clh_tail = &nodes[0]; // Свободный фиктивный узел.

struct thread {
    unsigned id;
    struct mcs_node mcs;
    struct clh_node *mine, *pred;
};
static struct thread threads[THREADS + 1]; // Поток 0 — главный.
static enum algorithm algorithm;

static void acquire(struct thread *t) {
    switch (algorithm) {
    case TICKET: {
        unsigned ticket = atomic_fetch_add(&next_ticket, 1);
        while (atomic_load(&serving) != ticket) _mm_pause();
        break;
    }
    case MCS: {
        struct mcs_node *me = &t->mcs;
        atomic_store(&me->next, NULL);
        atomic_store(&me->waiting, true);
        struct mcs_node *prev = atomic_exchange(&mcs_tail, me);
        if (!prev) break;
        atomic_store(&prev->next, me);
        while (atomic_load(&me->waiting)) _mm_pause();
        break;
    }
    case CLH:
        atomic_store(&t->mine->waiting, true);
        t->pred = atomic_exchange(&clh_tail, t->mine);
        while (atomic_load(&t->pred->waiting)) _mm_pause();
        break;
    }
}

static void release(struct thread *t) {
    switch (algorithm) {
    case TICKET:
        atomic_fetch_add(&serving, 1);
        break;
    case MCS: {
        struct mcs_node *me = &t->mcs;
        struct mcs_node *next = atomic_load(&me->next);
        if (!next) {
            struct mcs_node *expected = me;
            if (atomic_compare_exchange_strong(&mcs_tail, &expected, NULL)) break;
            // Хвост уже изменился, но сосед ещё не записал ссылку на себя.
            while (!(next = atomic_load(&me->next))) _mm_pause();
        }
        atomic_store(&next->waiting, false);
        break;
    }
    case CLH:
        atomic_store(&t->mine->waiting, false);
        t->mine = t->pred;
        break;
    }
}

static atomic_uint counter;
static unsigned first[THREADS];

static void *worker(void *arg) {
    struct thread *t = arg;
    for (unsigned i = 0; i < ROUNDS; ++i) {
        acquire(t);
        // Раздельные чтение и запись. Атомарность всей пары даёт только блокировка.
        unsigned n = atomic_load_explicit(&counter, memory_order_relaxed);
        if (n < THREADS) first[n] = t->id;
        atomic_store_explicit(&counter, n + 1, memory_order_relaxed);
        release(t);
    }
    return NULL;
}

static void test(enum algorithm which, const char *name) {
    const unsigned order[THREADS] = {3, 1, 4, 2};
    pthread_t workers[THREADS];
    algorithm = which;
    counter = 0;
    for (unsigned i = 0; i <= THREADS; ++i) {
        threads[i].id = i;
        threads[i].mine = &nodes[i + 1];
    }

    // Главный поток держит блокировку, пока все четыре потока не встанут в очередь.
    acquire(&threads[0]);
    for (unsigned i = 0; i < THREADS; ++i) {
        struct thread *t = &threads[order[i]];
        int err = pthread_create(&workers[i], NULL, worker, t);
        assert(!err);
        switch (which) {
        case TICKET:
            while (atomic_load(&next_ticket) != i + 2) _mm_pause();
            break;
        case MCS:
            while (atomic_load(&mcs_tail) != &t->mcs) _mm_pause();
            break;
        case CLH:
            while (atomic_load(&clh_tail) != t->mine) _mm_pause();
            break;
        }
    }
    release(&threads[0]);

    for (unsigned i = 0; i < THREADS; ++i) {
        int err = pthread_join(workers[i], NULL);
        assert(!err);
    }
    assert(memcmp(first, order, sizeof order) == 0);
    unsigned total = atomic_load(&counter);
    assert(total == THREADS * ROUNDS);
    printf("%-6s  FIFO = %u %u %u %u   counter = %u\n",
           name, first[0], first[1], first[2], first[3], total);
}

int main(void) {
    test(TICKET, "Ticket");
    test(MCS, "MCS");
    test(CLH, "CLH");
}
