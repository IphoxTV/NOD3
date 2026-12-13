/* Faithful instruction-sequence model of the PE64 managed
 * allocator (src/nod3_ir44_gc.h, n44_allocate) under real OS
 * threads, plus the atomic sequence that fixes it.
 *
 * Why a model: the PE64 backend emits Windows executables; on this
 * Linux cell the only PE64 execution is the Unicorn emulator with a
 * cooperative guest-thread scheduler, which never preempts inside
 * the allocator sequence, so it cannot exhibit the race. This
 * program reproduces the exact emitted load/store sequence with
 * volatile globals (every access a real load/store, no merging,
 * mirroring the emitted mov/add/mov) on real pthreads:
 *
 *   plain (pre-fix n44_allocate):
 *     r10 = used; r10 += charged; if (r10 > budget) fail;
 *     block = HeapAlloc(charged);
 *     block->next = head; head = block;
 *     r10 = used; r10 += charged; used = r10;
 *
 *   atomic (the fix, now n44_allocate_thread, lock xadd +
 *   lock cmpxchg loop):
 *     old = lock xadd [used], charged;
 *     if (old + charged > budget) { lock xadd [used], -charged; fail; }
 *     block = HeapAlloc(charged);   (rollback the charge on failure)
 *     do { block->next = head; } while (!lock cmpxchg [head], block);
 *
 * Two invariants are checked after joining all threads:
 *   1. every allocated block is reachable from head (none lost);
 *   2. used == charged bytes of all successful allocations, and
 *      successful allocations never exceed the budget.
 * The plain sequence breaks both under concurrency: two threads
 * read the same head and one block is orphaned (never swept by the
 * GC, its charge also lost from used), and the budget pre-check
 * reads a stale used so the cap is overshot while used undercounts.
 *
 * Build/run: see README.md. Exit 0 iff the atomic sequence holds
 * both invariants exactly (the plain one is expected to break
 * them; its numbers are the evidence, not a failure of this bench).
 */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Block {
    struct Block* next;
    uint64_t charged;
    char payload[48];
} Block;

#define THREADS 8
#define PER_THREAD 200000
#define CHARGED 64u
#define BUDGET (64u * 1024u * 1024u)

/* ---- plain sequence: volatile mirrors the emitted mov/add/mov -- */
static Block* volatile plain_head;
static volatile uint64_t plain_used;
static volatile uint64_t plain_allocated; /* successful allocs */
static volatile uint64_t plain_bytes;     /* their charged bytes */

static void* plain_worker(void* arg) {
    (void)arg;
    for (int i = 0; i < PER_THREAD; ++i) {
        uint64_t r10 = plain_used;
        r10 += CHARGED;
        if (r10 > BUDGET) continue; /* failure path */
        Block* block = (Block*)malloc(sizeof(Block));
        if (!block) continue;
        block->charged = CHARGED;
        block->next = plain_head;
        plain_head = block;
        r10 = plain_used;
        r10 += CHARGED;
        plain_used = r10;
        __atomic_fetch_add(&plain_allocated, 1, __ATOMIC_RELAXED);
        __atomic_fetch_add(&plain_bytes, CHARGED, __ATOMIC_RELAXED);
    }
    return NULL;
}

/* ---- atomic sequence: lock xadd reserve + lock cmpxchg push --- */
static Block* atomic_head;
static uint64_t atomic_used;
static uint64_t atomic_allocated;
static uint64_t atomic_bytes;

static void* atomic_worker(void* arg) {
    (void)arg;
    for (int i = 0; i < PER_THREAD; ++i) {
        uint64_t old = __atomic_fetch_add(&atomic_used, CHARGED,
                                          __ATOMIC_ACQ_REL);
        if (old + CHARGED > BUDGET) {
            __atomic_fetch_sub(&atomic_used, CHARGED, __ATOMIC_ACQ_REL);
            continue;
        }
        Block* block = (Block*)malloc(sizeof(Block));
        if (!block) {
            __atomic_fetch_sub(&atomic_used, CHARGED, __ATOMIC_ACQ_REL);
            continue;
        }
        block->charged = CHARGED;
        Block* expected = __atomic_load_n(&atomic_head, __ATOMIC_ACQUIRE);
        for (;;) {
            block->next = expected;
            if (__atomic_compare_exchange_n(&atomic_head, &expected,
                                            block, 0, __ATOMIC_ACQ_REL,
                                            __ATOMIC_ACQUIRE))
                break;
        }
        __atomic_fetch_add(&atomic_allocated, 1, __ATOMIC_RELAXED);
        __atomic_fetch_add(&atomic_bytes, CHARGED, __ATOMIC_RELAXED);
    }
    return NULL;
}

static uint64_t count_list(Block* head) {
    uint64_t n = 0;
    for (Block* b = head; b; b = b->next) ++n;
    return n;
}

static void run(void* (*worker)(void*)) {
    pthread_t threads[THREADS];
    for (int i = 0; i < THREADS; ++i)
        pthread_create(&threads[i], NULL, worker, NULL);
    for (int i = 0; i < THREADS; ++i) pthread_join(threads[i], NULL);
}

int main(void) {
    run(plain_worker);
    uint64_t plain_reachable = count_list(plain_head);
    printf("plain   allocated=%llu reachable=%llu lost=%llu "
           "used=%llu charged=%llu used_shortfall=%lld\n",
           (unsigned long long)plain_allocated,
           (unsigned long long)plain_reachable,
           (unsigned long long)(plain_allocated - plain_reachable),
           (unsigned long long)plain_used,
           (unsigned long long)plain_bytes,
           (long long)plain_bytes - (long long)plain_used);

    run(atomic_worker);
    uint64_t atomic_reachable = count_list(atomic_head);
    printf("atomic  allocated=%llu reachable=%llu lost=%llu "
           "used=%llu charged=%llu used_shortfall=%lld\n",
           (unsigned long long)atomic_allocated,
           (unsigned long long)atomic_reachable,
           (unsigned long long)(atomic_allocated - atomic_reachable),
           (unsigned long long)atomic_used,
           (unsigned long long)atomic_bytes,
           (long long)atomic_bytes - (long long)atomic_used);

    int ok = atomic_reachable == atomic_allocated &&
             atomic_used == atomic_bytes &&
             atomic_bytes <= BUDGET;
    printf("%s\n", ok ? "[PASS] atomic sequence exact"
                      : "[FAIL] atomic sequence broken");
    return ok ? 0 : 1;
}
