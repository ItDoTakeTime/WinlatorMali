#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include "../../winlator/include/thread_pool.h"

#define PRODUCER_COUNT 4
#define TASKS_PER_PRODUCER 256
#define STRESS_ROUNDS 32

static atomic_uint completedTasks;

typedef struct ProducerArgs {
    ThreadPool* pool;
    unsigned int taskCount;
} ProducerArgs;

static void countTask(void* param) {
    (void)param;
    atomic_fetch_add_explicit(&completedTasks, 1, memory_order_relaxed);
}

static void* produceTasks(void* param) {
    ProducerArgs* args = param;
    for (unsigned int i = 0; i < args->taskCount; i++) {
        ThreadPool_run(args->pool, countTask, NULL);
    }
    return NULL;
}

static void testConcurrentProducersAndWait(void) {
    ThreadPool* pool = ThreadPool_init(4);
    assert(pool != NULL);
    atomic_store_explicit(&completedTasks, 0, memory_order_relaxed);

    for (unsigned int round = 0; round < STRESS_ROUNDS; round++) {
        pthread_t producers[PRODUCER_COUNT];
        ProducerArgs args = {pool, TASKS_PER_PRODUCER};

        for (int i = 0; i < PRODUCER_COUNT; i++) {
            assert(pthread_create(&producers[i], NULL, produceTasks, &args) == 0);
        }
        for (int i = 0; i < PRODUCER_COUNT; i++) {
            assert(pthread_join(producers[i], NULL) == 0);
        }

        ThreadPool_wait(pool);
        unsigned int expected = (round + 1) * PRODUCER_COUNT * TASKS_PER_PRODUCER;
        assert(atomic_load_explicit(&completedTasks, memory_order_relaxed) == expected);
    }

    ThreadPool_destroy(pool);
}

int main(void) {
    testConcurrentProducersAndWait();
    puts("Thread-pool concurrency tests passed");
    return 0;
}
